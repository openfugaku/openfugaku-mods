"""Project checked reference records into host input and observation plans.

Published values resolve through the native catalog. Research-only facts and
qualification metadata remain explicit local inputs; a failed catalog lookup
never selects those values instead.
"""

import hashlib
import json
from compression import zstd
from copy import deepcopy
from functools import lru_cache

from tools import catalog_records, firmware_registry as registry, stock_facts

CATALOG_FACTS = (
    "controls",
    "debug_keys",
    "cfgdata_location",
    "ui_mode",
    "ui_modes",
    "remote_menu",
    "identity_checks",
    "menu_cursor",
)

MECHANICAL_REASON = "No electronic key established for this mechanical control"


class FirmwareIdentityError(ValueError):
    """Observation or catalog inputs belong to a different firmware image."""


class _Unlocated(ValueError):
    """A declared binding has no single located firmware input."""


def reference(entry):
    """Resolve an explicitly selected reference firmware and check its update."""
    identifier = entry["catalog_facts"]
    if not isinstance(identifier, str) or identifier != entry["id"]:
        raise ValueError("Catalog fact selection must name the registered firmware ID")
    return _verified_selection(entry)


def _verified_selection(entry):
    # Callers may edit the facts they derive, so each gets its own copy.
    selected = deepcopy(_resolved_selection(entry["id"], entry["source"]["sha256"]))
    update = selected["firmware"]["update"]
    if update is None or update["sha256"] != entry["source"]["sha256"]:
        raise FirmwareIdentityError("Catalog facts differ from the registered firmware identity")
    return selected


@lru_cache(maxsize=None)
def _resolved_selection(firmware_id, source_sha256):
    """Resolve each firmware/input identity once for this process."""
    from fujimod.emulator.catalog import resolve_firmware

    return resolve_firmware(firmware_id)


@lru_cache(maxsize=None)
def _control_document_ids(root):
    """Firmware IDs whose catalog directory holds a control-IDs document."""
    return frozenset(
        json.loads(path.with_name("firmware.json").read_bytes())["id"]
        for path in (catalog_records.catalog_root(root) / "firmware").glob("*/*/control-ids.generated.json")
    )


def _catalog_controls(entry, *, root):
    """Return the selection whose catalog documents own this firmware's controls.

    Firmware without a control-IDs document have no compiler input.
    """
    if entry.get("catalog_facts") is not None:
        selected = reference(entry)
    elif entry["id"] in _control_document_ids(root):
        selected = _verified_selection(entry)
    else:
        return None
    return selected if selected["control_ids"] is not None else None


def _catalog_body_manual_paths(root):
    """Resolve explicit registry model identities to catalog control documents."""
    from pathlib import Path
    identities = json.loads((root / "firmware/body-identities.json").read_bytes())
    if identities["schema"] != 1:
        raise ValueError("Unsupported body identity map schema")
    paths = {}
    for slug, identifier in identities["bodies"].items():
        if not isinstance(identifier, str) or identifier in ("", ".", "..") or Path(identifier).name != identifier:
            raise ValueError("Invalid catalog body identity: " + repr(identifier))
        paths[slug] = catalog_records.catalog_root(root) / "bodies" / identifier / "controls.json"
    return paths


def _catalog_body_manual_path(entry, *, root):
    return _catalog_body_manual_paths(root).get(entry.get("model_slug"))


def _physical_controls(entry, *, root):
    path = _catalog_body_manual_path(entry, root=root)
    if path is None:
        raise FileNotFoundError("No catalog control manual for " + entry["model"])
    physical = json.loads(path.read_bytes())
    if physical["schema"] != 1 or physical["body_id"] != path.parent.name:
        raise ValueError("Catalog physical control identity/schema differs: " + str(path))
    return physical


def canonical_bytes(document):
    return json.dumps(
        document, sort_keys=True, separators=(",", ":"), ensure_ascii=False
    ).encode()


def _connection(body, identifier, kind):
    matches = [row for row in body.get("connections") or () if row["id"] == identifier]
    if len(matches) != 1:
        raise ValueError("Control input requires one body connection: " + identifier)
    # A contact's interrupt line sits beside its pin (the X-T3's shutter stages); it is not a second contact.
    signals = [signal for signal in matches[0]["signals"] if signal["kind"] != "interrupt"]
    if not signals or any(signal["kind"] != kind for signal in signals):
        raise ValueError("Control input has incompatible body wiring: " + identifier)
    return signals


def _scanned_contact(signals, located, identifier):
    """The contact the firmware's key scanner reads. A button can close a second one: the X20's Fn button also
    pulls the pad its boot ROM reads for the SD start."""
    if len(signals) == 1:
        return signals[0]
    source = located["scanner"] and located["scanner"]["witness"]["source"]
    matches = [signal for signal in signals if signal["port"] << 16 | signal["pin"] == source]
    if len(matches) != 1:
        raise ValueError("No single contact of the body connection is the scanned one: " + identifier)
    return matches[0]


def _scanner_record(ids, scanner):
    """Address one scanner row from the table base, stride and located index."""
    if scanner is None:
        return None
    table = ids["scanner"]
    witness = scanner["witness"]
    return dict(
        address=table["base"] + table["stride"] * scanner["index"],
        stride=table["stride"],
        physical=witness["physical_key"],
        kind=int(witness["input_kind"].removeprefix("kind_")),
        source=witness["source"],
        lower=witness["lower"],
        upper=witness["upper"],
    )


def _wire(body, soc, ids, located):
    """Compile one located electrical predicate into the compiler's wire shape."""
    electrical = located["electrical"]
    kind = electrical["kind"]
    identifier = electrical.get("connection_id")
    if identifier is None and kind not in ("adc_conjunction", "adc_index_difference"):
        raise ValueError("Control input names no body connection: " + kind)
    if kind == "adc_conjunction":
        terms = []
        for term in electrical["terms"]:
            if "interval" in term:
                (signal,) = _connection(body, term["connection_id"], "adc")
                terms.append(dict(channel=signal["channel"], interval=deepcopy(term["interval"])))
            elif "expected_level" in term:
                (signal,) = _connection(body, term["connection_id"], "gpio")
                terms.append(dict(kind="gpio", port=signal["port"], pin=signal["pin"],
                                  active_level=int(term["expected_level"])))
            else:
                raise ValueError("Unsupported adc_conjunction term: " + str(term.get("connection_id")))
        wire = dict(kind=kind, terms=terms, via_callback=electrical["callback"],
                    expected_result=electrical["expected_result"])
    elif kind == "adc_index_difference":
        # One dial position read as the band index of one channel less that of another.
        wire = dict(kind=kind, difference=electrical["difference"], via_callback=electrical["callback"],
                    expected_result=electrical["expected_result"])
        for name in ("minuend", "subtrahend"):
            operand = electrical[name]
            (signal,) = _connection(body, operand["connection_id"], "adc")
            wire[name] = dict(channel=signal["channel"], bands=deepcopy(operand["bands"]))
        if wire["minuend"]["channel"] == wire["subtrahend"]["channel"]:
            raise ValueError("Analog index difference requires two distinct channels")
    elif kind == "adc_transition":
        channels=[signal["channel"] for signal in _connection(body,identifier,"adc")]
        if len(channels)!=2 or channels[0]==channels[1]:
            raise ValueError("Analog encoder requires two distinct ordered channels")
        wire=dict(kind=kind,connection_id=identifier,channels=channels,
            phase_map=deepcopy(electrical["phase_map"]),
            transitions=deepcopy(electrical["transitions"]),
            event=electrical["decoder_event"],
            calibration_offsets=deepcopy(electrical["calibration_offsets"]))
    elif kind == "gpio_transition":
        pins = [dict(port=signal["port"], pin=signal["pin"])
                for signal in _connection(body, identifier, "gpio")]
        if len(pins) != 2:
            raise ValueError("Transition encoder requires two ordered GPIO contacts")
        wire = dict(kind=kind, connection_id=identifier, pins=pins,
            phase_map=deepcopy(electrical["phase_map"]),
            transitions=deepcopy(electrical["transitions"]),
            event=electrical["decoder_event"], guard=electrical["guard"],
            threshold=electrical["threshold"])
    elif kind in ("gpio_quadrature", "gpio_fixed_cycle"):
        pins = [
            {key: signal[key] for key in ("port", "pin")}
            for signal in _connection(body, identifier, "gpio")
        ]
        wire = dict(kind="gpio_quadrature", connection_id=identifier, pins=pins)
        if kind == "gpio_fixed_cycle":
            wire["cycle_sign"] = electrical["cycle_sign"]
        else:
            wire |= dict(
                phase_map=deepcopy(electrical["phase_map"]),
                transitions=deepcopy(electrical["transitions"]),
                reset=deepcopy(electrical["reset"]),
                event=electrical["decoder_event"],
                guard=electrical["guard"],
                threshold=electrical["threshold"],
            )
    elif kind == "gpio":
        signal = _scanned_contact(_connection(body, identifier, "gpio"), located, identifier)
        wire = dict(
            kind="gpio",
            port=signal["port"],
            pin=signal["pin"],
            active_level=int(electrical["expected_level"]),
        )
    elif kind == "gpio_contacts":
        signals = _connection(body, identifier, "gpio")
        levels = electrical["expected_levels"]
        if len(signals) != len(levels):
            raise ValueError("GPIO predicate differs from body contact count: " + identifier)
        wire = dict(kind="gpio_contacts",
            pins=[dict(port=signal["port"], pin=signal["pin"]) for signal in signals],
            levels=[int(level) for level in levels], via_callback=electrical["callback"])
    elif kind == "adc":
        (signal,) = _connection(body, identifier, "adc")
        wire = dict(kind="adc", channel=signal["channel"])
        intervals = deepcopy(electrical["intervals"])
        callback = electrical.get("callback")
        if callback is None:
            (interval,) = intervals
            wire["interval"] = interval
        else:
            wire |= dict(
                intervals=intervals,
                via_callback=callback,
                expected_result=electrical["expected_result"],
            )
    elif kind == "serial_status":
        (signal,) = _connection(body, identifier, "serial_status")
        if (signal["register"], signal["mask"]) != (electrical["register"], electrical["mask"]):
            raise ValueError("Located status bits differ from body wiring: " + identifier)
        (block,) = [block for block in soc["blocks"] if block["id"] == signal["block_id"]]
        wire = dict(
            kind="serial_status",
            base=block["base"],
            register=signal["register"],
            mask=signal["mask"],
            active_value=electrical["active_value"],
        )
    else:
        raise ValueError("Unknown canonical control input kind: " + kind)
    record = _scanner_record(ids, located["scanner"])
    if record is not None:
        wire["scanner_record"] = record
    return wire


def _interface(body, soc, interface):
    if interface["kind"] == "power_switch":
        (signal,) = _connection(body, interface["connection_id"], "gpio")
        (gpio,) = [
            block
            for block in soc["blocks"]
            if block["kind"] == "gpio" and block["id"] == "gpio"
        ]
        serial = {
            key: interface[key]
            for key in ("endpoint", "register", "mask", "on_value", "off_value")
        }
        controller = (body.get("microcontroller") or {}).get("controller_id")
        if controller is not None:
            serial["controller_id"] = controller
        return {
            "kind": "power_switch",
            "gpio": {
                "base": gpio["base"],
                "port": signal["port"],
                "pin": signal["pin"],
                "on_level": int(signal["active_level"]),
                "saved_inputs": interface["saved_inputs"],
            },
            "serial": serial,
        }
    if interface["kind"] == "prefixed_touch":
        (signal,) = _connection(body, interface["connection_id"], "serial")
        return {
            key: deepcopy(value)
            for key, value in interface.items()
            if key != "connection_id"
        } | {"address": signal["address"], "channel": signal["channel"]}
    raise ValueError("Unknown canonical control interface: " + interface["kind"])


def _declarations(identifier, behavior):
    """Return action bindings and positions for a control's declared behavior.

    An action maps to (control identity, binding) pairs. A pad direction's
    identity is `<control>.<direction>`, the name the control-IDs document uses.
    The catalog omits an unbound binding and an empty stage, direction or
    position list, so an absent field reads as unbound.
    """
    actions = {}
    positions = []
    if behavior is None:
        return actions, positions
    kind = behavior["kind"]
    if kind == "button":
        actions["press"] = [(identifier, behavior.get("press"))]
    elif kind == "shutter":
        for stage, bindings in (behavior.get("stages") or {}).items():
            actions[stage] = [(identifier, binding) for binding in bindings] if bindings is not None else [(identifier, None)]
    elif kind == "pad":
        for direction, binding in (behavior.get("directions") or {}).items():
            actions[direction] = [(identifier + "." + direction, binding)]
    elif kind == "rocker":
        actions["decrease"] = [(identifier, behavior.get("decrease"))]
        actions["increase"] = [(identifier, behavior.get("increase"))]
    elif kind in ("dial", "ring"):
        motion = behavior["motion"]
        if motion["kind"] == "steps":
            actions["decrease"] = [(identifier, motion.get("decrease"))]
            actions["increase"] = [(identifier, motion.get("increase"))]
        else:
            positions = motion.get("positions") or []
    elif kind == "lever" and behavior.get("momentary"):
        for position in behavior.get("positions") or []:
            actions[position["id"]] = [(identifier, position.get("key"))]
    elif kind in ("switch", "lever"):
        positions = behavior.get("positions") or []
    if behavior.get("press") is not None:
        actions["press"] = [(identifier, behavior["press"])]
    return actions, positions


def _located(ids, events, control_id, binding):
    """Return the one located input that a binding names for this control."""
    if binding is None:
        raise _Unlocated("Physical action has no located firmware binding")
    name = binding["name"]
    event = events[binding["kind"]].get(name)
    if event is None:
        raise _Unlocated("Firmware has no input named " + name)
    candidates = [
        row
        for row in ids["inputs"]
        if row["event"] == event
        and row["target"]["kind"] == "control"
        and row["target"]["control_id"] == control_id
    ]
    if binding["kind"] == "debug_key":
        candidates = [row for row in candidates if row["debug_key"] == name]
    chosen = [row for row in candidates if row["electrical"] is not None] or candidates
    if not chosen:
        raise _Unlocated("Firmware input for " + name + " is not located")
    if len(chosen) != 1:
        raise _Unlocated("Firmware input for " + name + " is not unique")
    return chosen[0]


def _control_row(identifier, control, ids, events, body, soc):
    """Build the compiler row for one physical control; unlocated controls stay empty."""
    row = dict(keys=[], input=None, actions={}, positions=[], unavailable_reason=None)
    if control["mechanical"]:
        row["unavailable_reason"] = MECHANICAL_REASON
        return row
    actions, positions = _declarations(identifier, control.get("behavior"))
    # A scanner-row identity (`{"kind": "scanner_row", "row": ...}`) names a generated
    # scanner row, not a firmware key this compiler can locate; such positions and actions are left out.
    positions = [item for item in positions if item.get("key") is None or "name" in item["key"]]
    actions = {
        action: group
        for action, group in actions.items()
        if not any(binding is not None and "name" not in binding for _, binding in group)
    }
    try:
        located = {}
        for group in actions.values():
            for control_id, binding in group:
                if binding is None:
                    raise _Unlocated("Physical action has no located firmware binding")
                located.setdefault(
                    binding["name"], (_located(ids, events, control_id, binding), binding)
                )
        for position in positions:
            key = position.get("key")
            if key is None:
                raise _Unlocated("Physical position has no located firmware binding")
            located.setdefault(key["name"], (_located(ids, events, identifier, key), key))
    except _Unlocated as error:
        row["unavailable_reason"] = str(error)
        return row
    wires = {
        name: [_wire(body, soc, ids, found)]
        for name, (found, _) in located.items()
        if found["electrical"] is not None
    }
    row["input"] = wires or None
    row["keys"] = list(located)
    row["actions"] = {
        action: dict(keys=[binding["name"] for _, binding in group])
        for action, group in actions.items()
    }
    row["positions"] = [
        dict(position=item["id"], keys=[item["key"]["name"]], active=item.get("asserted"))
        for item in positions
    ]
    for connection in control.get("connection_ids") or ():
        if connection in ids["interfaces"]:
            row["interface"] = _interface(body, soc, ids["interfaces"][connection])
    return row


def control_rows(physical, ids, body, soc):
    """Compile every physical control into the rows the contact compiler reads.

    Each binding resolves through the firmware's debug-key or native-name table
    to one located input of the same control. Unlocated controls keep empty rows
    with their reason, so the compiler reports them and never invents wires.
    """
    events = dict(
        debug_key={row["name"]: row["event"] for row in ids["debug_keys"]},
        native_input={
            row["name"]: row["event"]
            for row in (ids["native_key_names"] or {"rows": []})["rows"]
        },
    )
    return {
        identifier: _control_row(identifier, control, ids, events, body, soc)
        for identifier, control in physical["controls"].items()
    }


def control_facts(selected, location):
    """Return the controls fact value compiled from the selected catalog documents."""
    physical = selected["physical_controls"]
    ids = selected["control_ids"]
    if physical is None or ids is None:
        raise ValueError("Reference firmware has no physical control documents")
    controls = {}
    unavailable = []
    for identifier, row in control_rows(
        physical, ids, selected["body"], selected["soc"]
    ).items():
        reason = row.pop("unavailable_reason")
        if reason is not None:
            unavailable.append({"control": identifier, "reason": reason})
        controls[identifier] = row
    used = {key for row in controls.values() for key in row["keys"]}
    vocabulary = list(ids["debug_keys"]) + list(
        (ids["native_key_names"] or {"rows": []})["rows"]
    )
    readers = ids.get("input_readers") or {}
    scanner = readers.get("scanner")
    return {
        "controls": controls,
        **({"analog_levels": physical["analog_levels"]} if physical.get("analog_levels") is not None else {}),
        "debug_keys_available": bool(ids["debug_keys"]),
        "unmatched_controls": unavailable,
        "unmatched_positions": [],
        "unmatched_actions": [],
        "unmatched_inputs": [],
        "unclaimed_adc_inputs": [
            _wire(selected["body"], selected["soc"], ids, row)
            for row in ids["inputs"]
            if row["target"]["kind"] == "unclaimed"
            and (row.get("electrical") or {}).get("kind") == "adc"
        ],
        "unmatched_key_names": [row["name"] for row in vocabulary if row["name"] not in used],
        "input_readers": {
            "calibration": {"reader": readers.get("calibration"), "location": location},
            "scanner": None
            if scanner is None
            else {
                "stable_offset": scanner["stable_offset"],
                "reader": scanner["routine"]["address"],
                "size": scanner["routine"]["size"],
                "sha256": scanner["routine"]["sha256"],
            },
        },
        "scanner": ids["scanner"],
        "native_key_names": ids["native_key_names"],
    }


def observation_values(selected):
    """Compile catalog-owned observation values; controls come from control_facts."""
    generated = selected["firmware"]["generated_facts"]
    if generated is None:
        raise ValueError("Reference firmware has no observation facts")
    observation = generated["observation"]
    modes = generated["additional_ui_modes"]
    if observation is None or modes is None or generated["menu_keys"] is None:
        raise ValueError("Reference firmware has no menu observation facts")
    return {
        "cfgdata_location": generated["cfgdata_location"],
        "ui_mode": observation["ui_mode"],
        "ui_modes": dict(
            rec=observation["rec_mode"], setup_rec=observation["setup_mode"], **modes
        ),
        "remote_menu": {
            "uncached_alias": generated["uncached_alias"],
            "menu_node_address": observation["menu_node"],
            "menu_active_address": observation["menu_active"],
            "pending_mode_address": observation["pending_mode"],
            "keys": generated["menu_keys"],
        },
        "identity_checks": generated["identity_checks"],
        "menu_cursor": generated["menu_cursor"],
    }


def _semantics(value):
    if isinstance(value, dict):
        return {
            key: _semantics(item)
            for key, item in value.items()
            if key
            not in ("proof", "active_level_proof", "predicate_proof", "record_bytes")
            and not key.startswith("unmatched_")
        }
    if isinstance(value, list):
        return [_semantics(item) for item in value]
    return value


def firmware_document(entry, *, root=None):
    """Read research facts and replace explicitly catalog-owned values."""
    root = registry.ROOT if root is None else root
    path = (stock_facts.firmware_file(entry, "facts.json") if root == registry.ROOT
            else root / entry["_dir"].relative_to(registry.ROOT) / "facts.json")
    data = json.loads(path.read_bytes())
    if (
        data["firmware_id"] != entry["id"]
        or data["firmware_sha256"] != entry["source"]["sha256"]
    ):
        raise FirmwareIdentityError("Observation facts differ from the registered firmware")
    if entry.get("catalog_facts") is not None:
        selected = reference(entry)
        values = observation_values(selected)
        location = values["cfgdata_location"]
    else:
        selected = _catalog_controls(entry, root=root)
        if selected is None:
            return data
        values = {}
        # The compiler falls back to the research cfgdata_location fact.
        location = None
    values["debug_keys"] = selected["control_ids"]["debug_keys"]
    for name, value in values.items():
        previous = data["facts"].get(name)
        confirmed = (
            previous.get("emulator_confirmed", False)
            if previous is not None
            and _semantics(previous["value"]) == _semantics(value)
            else False
        )
        data["facts"][name] = {
            "value": value,
            "locator": "catalog." + entry["id"] + "." + name,
            "emulator_confirmed": confirmed,
        }
    from .locators.facts import fact
    data["facts"]["controls"] = fact(
        control_facts(selected, location), "catalog." + entry["id"] + ".controls"
    )
    data["reference_sha256"] = hashlib.sha256(canonical_bytes(selected)).hexdigest()
    return data


def _manual_positions(control):
    return control.get("positions") or []


def _manual_kind(behavior, mechanical):
    """Name a control's manual kind in the vocabulary the locators and compiler read."""
    if behavior is None:
        return "mechanical" if mechanical else "unknown"
    return "joystick" if behavior["kind"] == "pad" else behavior["kind"]


def _manual_control(identifier, source):
    behavior = source.get("behavior")
    positions = [
        position["id"]
        if position.get("description") is None and position.get("label") == position["id"]
        else {
            "id": position["id"],
            "printed": position.get("label"),
            "description": position.get("description"),
        }
        for position in _manual_positions(source)
    ]
    item = dict(
        id=identifier,
        name=source["name"],
        kind=_manual_kind(behavior, source["mechanical"]),
        location=source["location"],
        pushable=source["pushable"],
        assignable=source["assignable"],
        positions=positions,
    )
    if behavior is not None and behavior["kind"] == "lever":
        item["momentary"] = behavior.get("momentary")
    for key in ("default_function", "manual_page"):
        if source.get(key) is not None:
            item[key] = source[key]
    return item


def body_manual(entry, *, root=None):
    """Read the selected body's catalog manual, independently of hardware or firmware input facts."""
    root = registry.ROOT if root is None else root
    physical = _physical_controls(entry, root=root)
    return dict(
        model=entry["model"],
        manual=physical["manual"],
        controls=[_manual_control(identifier, source)
                  for identifier, source in physical["controls"].items()],
    )


def has_body_manual(entry, *, root=None):
    root = registry.ROOT if root is None else root
    path = _catalog_body_manual_path(entry, root=root)
    return path is not None and path.is_file()


def merge_qualification(entry, before, observed):
    """Merge observed annotations while preserving original research evidence."""
    from .locators.facts import merge_changes

    path = entry["_dir"] / "facts.json"
    stored = json.loads(path.read_bytes())
    current = firmware_document(entry)
    merged = merge_changes(before, current, observed)
    if entry.get("catalog_facts") is not None:
        for name in CATALOG_FACTS:
            if _semantics(merged["facts"][name]["value"]) != _semantics(
                current["facts"][name]["value"]
            ):
                raise ValueError("Qualification cannot replace a reference fact: " + name)
            if name in stored["facts"]:
                annotation = deepcopy(stored["facts"][name])
                annotation["emulator_confirmed"] = merged["facts"][name][
                    "emulator_confirmed"
                ]
                merged["facts"][name] = annotation
    # Controls are a catalog projection, not a persistent research observation.
    merged["facts"] = {name: item for name, item in merged["facts"].items() if name != "controls"}
    return merged


def calibration_input(entry, *, root=None):
    """Combine canonical analog geometry with explicit calibration asset locations."""
    root = registry.ROOT if root is None else root
    path = (
        root
        / entry["_dir"].relative_to(registry.ROOT).parent
        / "control-calibration.json"
    )
    if not path.is_file():
        return {}
    provider = json.loads(path.read_bytes())
    if entry.get("catalog_facts") is None:
        return provider
    physical = reference(entry)["physical_controls"]
    if physical is None or provider.get("schema") != 1:
        raise ValueError("Control calibration requires declared analog geometry")
    return dict(
        schema=1,
        analog_levels=physical.get("analog_levels"),
        **{
            key: provider[key]
            for key in ("source", "observation", "nand_configuration")
            if key in provider
        },
    )


def calibration_image(entry, *, profile=None, read_nand=None, root=None):
    """The firmware configuration image that parameterizes ADC input windows.

    The image is the declared calibration source, or the NAND configuration
    slice the selected firmware loads. A caller that reads the running board's
    NAND supplies ``read_nand``; otherwise the same bytes are read from the
    checked firmware image. ``None`` means the firmware declares no calibrated
    ADC controls.
    """
    from emulator.boards.profile import checked_bytes, number

    root = registry.ROOT if root is None else root
    value = calibration_input(entry, root=root) if profile is None else profile
    if value.get("source"):
        image = checked_bytes(root, value["source"])
        return zstd.decompress(image) if value["source"]["path"].endswith(".zst") else image
    declaration = (value.get("nand_configuration") or {}).get(entry["id"])
    if declaration is None:
        return None
    size = number(declaration["size"], positive=True)
    if read_nand is not None:
        image = bytes(read_nand(number(declaration["offset"]), size))
        if (
            len(image) != size
            or hashlib.sha256(image).hexdigest() != declaration["sha256"]
        ):
            raise ValueError(
                "Presented NAND configuration differs from its declared hash"
            )
        return image
    from .physical_keys import declared_nand_configuration

    image, _ = declared_nand_configuration(entry["id"])
    if image is None:
        raise ValueError("NAND configuration calibration is unavailable")
    return image


def control_selection(entry, selection=None):
    """Attach the checked configuration-location fact the control compiler reads.

    The published catalog carries that fact for firmwares whose observation
    values are catalog-owned; other firmwares keep it in their research facts.
    Both name the same located address, so the compiler receives one shape.
    """
    from fujimod.emulator.catalog import resolve_firmware

    value = resolve_firmware(entry["id"]) if selection is None else selection
    firmware = value.get("firmware") or {}
    generated = firmware.get("generated_facts") or {}
    if generated.get("cfgdata_location") is not None:
        return value
    location = (
        firmware_document(entry).get("facts", {}).get("cfgdata_location", {}).get("value")
    )
    if location is None:
        return value
    return dict(
        value,
        firmware=dict(
            firmware,
            generated_facts=dict(generated, cfgdata_location=location),
        ),
    )
