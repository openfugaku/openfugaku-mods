#!/usr/bin/env python3
"""Generate the selected stock HDMI/display ABI and hook contract."""
from collections import ChainMap
import hashlib
import json
import os
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[6]

import capstone
from decomp.tools import stock_symbols
from decomp.tools import mod_port
from decomp.tools import stock_code
from decomp.tools import mod_symbols
from tools import firmware_registry as registry
from tools import function_bounds
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, run_generator
from decomp.mods.lib.screen.exr2.panel_mirror.preview_state_contract import (qualify_preview_state_fields, PreviewStateContractError,
                                                         BODY_NAMES as PREVIEW_FUNCTIONS)
from decomp.mods.lib.screen.exr2.panel_mirror import worker_contract
from tools import stock_facts


MOD_DIR = Path(__file__).resolve().parent
ASSETS_PATH = MOD_DIR / "assets.json"
SOURCE = "x70-110"
TARGETS = {SOURCE, "xe2-411", "xe2s-111"}
ROOT_NAMES = (
    "frame_policy", "operation_preview_state", "display_configuration_selection",
    "display_engine_bank", "display_runtime_bank", "graphic_selection", "hdmi_runtime",
)
ABI_FUNCTIONS = (
    "display_select_source", "display_read_selection", "display_store_configuration",
    "display_set_primary_registration", "display_configure_mode_candidate",
    "display_update_context_config", "display_engine_initialize",
    "display_engine_load_configuration", "display_engine1_configuration_word",
    "display_save_context", "display_request_update", "display_queue_completion",
    "display_release_runtime", "hdmi_enter_active_state", "hdmi_update_feature",
)
SOURCE_INPUTS = (
    "decomp/mods/lib/screen/exr2/panel-mirror/assets.json",
    "decomp/mods/lib/screen/exr2/panel-mirror/generate.py",
    "decomp/mods/lib/screen/exr2/panel-mirror/preview_state_contract.py",
    "decomp/mods/lib/screen/exr2/panel-mirror/worker_contract.py",
    "decomp/mods/lib/screen/exr2/panel-mirror/lib.json",
    "decomp/mods/lib/screen/exr2/panel-mirror/hdmi_rec.c",
    "decomp/mods/lib/screen/exr2/panel-mirror/hdmi_rec.h",
    "decomp/mods/lib/screen/exr2/panel-mirror/follow.c",
    "decomp/mods/lib/screen/exr2/panel-mirror/thunks.S",
    "decomp/mods/lib/resources/native_state_inputs.py",
    "decomp/mods/lib/resources/native-state/assets.json",
    "decomp/mods/lib/resources/native-state/generate.py",
    "uv.lock",
)
DEPENDENCIES = (
    "decomp/tools/mod.py",
    "decomp/tools/mod_port.py",
    "decomp/tools/mod_symbols.py", "decomp/tools/stock_code.py",
    "decomp/tools/mod_layout.py",
    "decomp/tools/mod_facts.py",
    "decomp/tools/build.py",
    "decomp/tools/build_symbols.py",
    "tools/firmware_registry.py",
    "tools/corpus.py",
    "tools/bringup/locators/firmware_image.py",
    "decomp/mods/lib/resources/stock_choice_inputs.py",
)


def _fail(message):
    raise StockInputError("HDMI ABI " + message)


def _same(actual, expected, label):
    if actual != expected:
        _fail(label + " differs from the checked contract")


def _number(value, label):
    try:
        return int(value, 0) if isinstance(value, str) else int(value)
    except (TypeError, ValueError) as error:
        raise StockInputError("HDMI ABI invalid " + label) from error


def _include(inputs, path):
    path = Path(path)
    # Record the logical snapshot path before following linked dependencies.
    try:
        relative = Path(os.path.abspath(path)).relative_to(ROOT)
    except ValueError:
        relative = None
    path = path.resolve()
    try:
        if relative is None:
            relative = path.relative_to(ROOT)
    except ValueError as error:
        try:
            relative = Path(".tools") / path.relative_to((ROOT / ".tools").resolve())
        except ValueError:
            raise StockInputError("HDMI ABI input is outside the workspace") from error
    if (ROOT / relative).resolve() != path or not path.is_file():
        _fail("input is unavailable: " + str(relative))
    inputs[str(relative)] = hashlib.sha256(path.read_bytes()).hexdigest()


def _include_firmware(inputs, entry):
    _include(inputs, Path(entry["_dir"]) / "firmware.json")
    for unit in set(registry.unit_names(entry)) | {"main"}:
        try:
            manifest = registry.mapped_manifest(entry, unit=unit)
        except (ValueError, FileNotFoundError, KeyError):
            continue
        _include(inputs, registry.unit_path(entry, "mapped", unit) / "manifest.json")
        for section in manifest["sections"]:
            _include(inputs, ROOT / section["file"])
        _include(inputs, function_bounds.slice_path(entry))
    for path in stock_symbols.input_files(entry):
        _include(inputs, path)


def _include_map(inputs, path):
    """Include the reviewed-data files consulted by load_map verification."""
    _include(inputs, path)
    if path.suffix == ".json":
        return
    import csv
    _include(inputs, path.with_suffix(".json"))
    for row in csv.DictReader(path.read_text().splitlines(), delimiter="\t"):
        if row["tier"] == "reviewed-data":
            evidence = json.loads(row["evidence"])
            _include(inputs, ROOT / evidence["layout_map"])
        elif row["tier"] == "reviewed-native-data":
            _include(inputs, path.parent / "mod-native-reviewed.json")


def _input_snapshot(firmware_id, target=None, entry=None):
    """Hash the complete source and selected map/ROM closure used by this run."""
    if firmware_id not in TARGETS:
        _fail("generation is unsupported for selected firmware")
    if target is None:
        try:
            target = json.loads((ROOT / "decomp/mods/targets" / (firmware_id + ".json")).read_text())
        except (OSError, json.JSONDecodeError) as error:
            raise StockInputError("HDMI ABI target description is unavailable") from error
    if entry is None:
        entry = registry.load(firmware_id)
    inputs = {}
    for relative in SOURCE_INPUTS:
        _include(inputs, ROOT / relative)
    _include(inputs, ROOT / "decomp/mods/targets" / (firmware_id + ".json"))
    _include(inputs, stock_facts.firmware_file(entry, "facts.json"))
    for key in ("mod_facts", "symbol_map", "layout_map"):
        if target.get(key):
            _include_map(inputs, stock_facts.target_file(target, key))
    _include_firmware(inputs, entry)
    source_entry = entry if firmware_id == SOURCE else registry.load(SOURCE)
    if firmware_id != SOURCE:
        _include_map(inputs, mod_symbols.ledger_map(entry))
        _include(inputs, stock_facts.firmware_file(source_entry, "facts.json"))
        _include_firmware(inputs, source_entry)
    for relative in DEPENDENCIES:
        _include(inputs, ROOT / relative)
    return inputs


def _load_assets(path=ASSETS_PATH):
    try:
        assets = json.loads(Path(path).read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise StockInputError("HDMI ABI assets.json is invalid") from error
    if assets.get("schema") != 1 or assets.get("source_firmware") != SOURCE:
        _fail("asset contract identity is invalid")
    return assets


def _read_rows(firmware_id, assets):
    """Read checked roots and selected functions from the ordinary maps."""
    try:
        target, stocks, selected, _ = mod_port.load_target(firmware_id)
        entry = registry.load(firmware_id)
        rows = ChainMap({}, selected)
        if firmware_id != SOURCE:
            ordinary, _ = mod_symbols.load_map(
                mod_symbols.ledger_map(entry), entry, units=["main"])
            names = set(ABI_FUNCTIONS) | set(assets["hook_function_pins"]) | set(PREVIEW_FUNCTIONS)
            for name in names:
                found = ordinary.get(name)
                if found is None:
                    continue
                previous = rows.get(name)
                if previous is not None:
                    for key in ("kind", "x70_address", "other_address", "x70_ranges", "other_ranges"):
                        left, right = previous.get(key), found.get(key)
                        if key.endswith("_address") and left is not None and right is not None:
                            left, right = _number(left, key), _number(right, key)
                        elif key.endswith("_ranges"):
                            left = json.loads(left or "[]")
                            right = json.loads(right or "[]")
                        if left != right:
                            _fail("selected and ordinary maps disagree for " + name)
                else:
                    rows[name] = found
        read = stock_code.reader([(item["base"], item["data"]) for item in stocks])
    except (stock_code.SymbolError, stock_code.SymbolError, registry.RegistryError,
            KeyError, OSError, ValueError) as error:
        if isinstance(error, StockInputError):
            raise
        raise StockInputError("HDMI ABI selected map is unavailable: " + str(error)) from error
    if target.get("name") != firmware_id or target.get("firmware") != firmware_id:
        _fail("selected target identity changed")
    if entry["source"]["sha256"] != assets["firmware_sha256"].get(firmware_id):
        _fail("selected firmware identity changed")
    return target, entry, rows, read


def _ranges(row, side, name):
    try:
        ranges = json.loads(row.get(side + "_ranges", ""))
    except (TypeError, json.JSONDecodeError) as error:
        raise StockInputError("HDMI ABI has no complete body map for " + name) from error
    if (not isinstance(ranges, list) or not ranges
            or any(type(span) is not list or len(span) != 2
                   or type(span[0]) is not int or type(span[1]) is not int
                   or span[0] % 4 or span[1] <= span[0] or (span[1] - span[0]) % 4
                   for span in ranges)
            or any(left[1] > right[0] for left, right in zip(ranges, ranges[1:]))):
        _fail(name + " map does not describe complete ordered A32 bodies")
    return ranges


def _body(firmware_id, name, row, read, assets, *, pinned=True):
    if row is None or row.get("kind") != "function":
        _fail(name + " is not mapped as a function")
    side = "other"
    entry = _number(row.get(side + "_address"), name + " entry")
    unit = row.get("other_unit", "main")
    ranges = _ranges(row, side, name)
    if unit != "main" or ranges[0][0] != entry:
        _fail(name + " is not a complete main-unit body")
    data = b"".join(read(start, end - start) for start, end in ranges)
    digest = hashlib.sha256(data).hexdigest()
    mapped_digest = row.get("other_sha256")
    if mapped_digest and mapped_digest != digest:
        _fail(name + " selected-map body digest changed")
    if firmware_id != SOURCE and not mapped_digest:
        _fail(name + " ordinary target map has no body digest")
    source_entry = _number(row.get("x70_address"), name + " source entry")
    if pinned:
        try:
            pins = {**assets["hook_function_pins"], **assets["abi_function_pins"]}
            expected = pins[name][firmware_id]
        except KeyError as error:
            raise StockInputError("HDMI ABI has no pinned hook body: " + name) from error
        if (entry != expected["entry"] or ranges != expected["ranges"] or digest != expected["sha256"]
                or source_entry != pins[name][SOURCE]["entry"]):
            _fail(name + " complete body differs from its pinned contract")
    return dict(entry=entry, source_entry=source_entry, ranges=ranges,
                size=sum(end - start for start, end in ranges), sha256=digest,
                grade=row.get("tier"), unit=unit)


def _root(firmware_id, name, row, assets):
    if row is None or row.get("kind") != "data" or row.get("other_unit", "main") != "main":
        _fail(name + " is not a selected main-unit data root")
    address = _number(row.get("other_address"), name + " root")
    source_address = _number(row.get("x70_address"), name + " source root")
    if (address != assets["root_pins"][firmware_id][name]
            or source_address != assets["root_pins"][SOURCE][name]):
        _fail(name + " selected root differs from its reviewed pair")
    return dict(address=address, source_address=source_address,
                grade=row.get("tier"), unit="main")


def _decode(read, address, size):
    decoder = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    decoder.detail = True
    instructions = list(decoder.disasm(read(address, size), address))
    if len(instructions) * 4 != size or any(ins.size != 4 for ins in instructions):
        _fail("mapped body contains undecodable A32 bytes")
    return instructions


def _body_instructions(read, body):
    result = []
    for start, end in body["ranges"]:
        result.extend(_decode(read, start, end - start))
    return result


def _at(read, body, offset):
    return _decode(read, body["entry"] + offset, 4)[0]


def _word(read, address):
    return int.from_bytes(read(address, 4), "little")


def _expect(read, body, offset, mnemonic, operands):
    ins = _at(read, body, offset)
    if (ins.mnemonic, ins.op_str) != (mnemonic, operands):
        _fail(f"bound instruction changed at {body['entry']:#x}+{offset:#x}")
    return dict(address=ins.address, mnemonic=ins.mnemonic, operands=ins.op_str,
                bytes=ins.bytes.hex())


def _expect_root(read, body, offset, register, address):
    return [_expect(read, body, offset, "movw", f"{register}, #{address & 0xffff:#x}"),
            _expect(read, body, offset + 4, "movt", f"{register}, #{address >> 16:#x}")]


def _branch_target(word, address):
    if word >> 28 == 0xF or (word >> 25) & 7 != 0b101:
        return None
    displacement = word & 0xFFFFFF
    if displacement & 0x800000:
        displacement -= 1 << 24
    return address + 8 + 4 * displacement


def _hook_contract(firmware_id, bodies, read, assets):
    hooks = assets["hooks"]
    result = {}
    record = bodies["record_build_display_config"]
    site = hooks["record_build_display_config"]["site"]
    default = hooks["record_build_display_config"]["resume_default"]
    join = hooks["record_build_display_config"]["resume_mapped"]
    site_word = _word(read, record["entry"] + site)
    if (_branch_target(site_word, record["entry"] + site) != record["entry"] + default
            or (_at(read, record, join).mnemonic, _at(read, record, join).op_str)
            != ("str", "r3, [r4, #0x14]")):
        _fail("REC format hook branch or mapped join changed")
    result["record_build_display_config"] = dict(
        site=site, site_word=site_word, default_resume_offset=default,
        mapped_resume_offset=join, live_registers={"ui_format_index": "r3", "output": "r4", "rec_mode": "r6"})

    through = hooks["operation_start_through_4002"][firmware_id]
    body = bodies["operation_start_through_4002"]
    expected_compare = 0xE1530002
    site_word = _word(read, body["entry"] + through["site"])
    if site_word != expected_compare:
        _fail("4002 compare site word changed")
    previous = _at(read, body, through["site"] - 4)
    resume = _at(read, body, through["resume"])
    if ((previous.mnemonic, previous.op_str) != ("ldr", "r3, [r3, #0x128]")
            or (resume.mnemonic, resume.op_str) != ("cmpne", "r3, #3")):
        _fail("4002 panel input or continuation changed")
    result["operation_start_through_4002"] = dict(
        site=through["site"], site_word=site_word, resume_offset=through["resume"],
        panel_register="r3", compare_zero_register="r2", panel_offset=0x128)

    for name, expected_word, previous_pair in (
            ("operation_start_preview_stage_4003", 0xE3530000, ("ldr", "r3, [r4, #0x128]")),
            ("operation_start_extended_stage_4004", 0xE1530002, ("ldr", "r3, [r3, #0x128]"))):
        spec = hooks[name]
        body = bodies[name]
        site_word = _word(read, body["entry"] + spec["site"])
        previous = _at(read, body, spec["site"] - 4)
        resume = _at(read, body, spec["resume"])
        if (site_word != expected_word or (previous.mnemonic, previous.op_str) != previous_pair
                or (resume.mnemonic, resume.op_str) != ("cmpne", "r3, #3")):
            _fail(name + " panel compare or continuation changed")
        result[name] = dict(site=spec["site"], site_word=site_word,
                            resume_offset=spec["resume"], panel_register="r3", panel_offset=0x128)

    spec = hooks["s54_configure_auxiliary_profile_mode"]
    body = bodies["s54_configure_auxiliary_profile_mode"]
    site_word = _word(read, body["entry"] + spec["site"])
    resume = _at(read, body, spec["resume"])
    if (site_word != 0xE594100C or resume.mnemonic not in ("bl", "blx")
            or resume.operands[0].type != capstone.arm.ARM_OP_IMM):
        _fail("SACLAC cold-restart load or continuation changed")
    result["s54_configure_auxiliary_profile_mode"] = dict(
        site=spec["site"], site_word=site_word, resume_offset=spec["resume"],
        request_register="r4", warm_cold_word_offset=0x0c,
        continuation_call_target=resume.operands[0].imm)
    return result


def _policy_contract(firmware_id, body, root, read, assets):
    expected = assets["policy_offsets"][firmware_id]
    root_low, root_high = root["address"] & 0xFFFF, root["address"] >> 16
    exact = [
        ("movw", root_low), ("movt", root_high), ("movw", expected["ui_mode"]),
        ("ldr", None), ("movw", expected["inhibit"]), ("ldr", None),
    ]
    actual = []
    for offset in (8, 12, 16, 20, 24, 28):
        ins = _at(read, body, offset)
        immediate = ins.operands[1].imm if len(ins.operands) > 1 and ins.operands[1].type == capstone.arm.ARM_OP_IMM else None
        actual.append((ins.mnemonic, immediate))
    if actual != exact:
        _fail("frame-policy root or selected mode/inhibit field loads changed")
    if (_at(read, body, 20).op_str != "r0, [r3, r2]"
            or _at(read, body, 28).op_str != "r3, [r3, r2]"):
        _fail("frame-policy selector loads changed")
    _expect_root(read, body, 8, "r3", root["address"])
    _expect(read, body, 16, "movw", f"r2, #{expected['ui_mode']:#x}")
    _expect(read, body, 24, "movw", f"r2, #{expected['inhibit']:#x}")
    return dict(root=root["address"], ui_mode_offset=expected["ui_mode"],
                inhibit_offset=expected["inhibit"], diagnostic_fields={"current_setting_word": 0, "sub_8": 8})


def _native_mode(entry, policy):
    path = stock_facts.firmware_file(entry, "facts.json")
    raw = path.read_bytes()
    try:
        fact = json.loads(raw)["facts"]["ui_mode"]
        address, locator = fact["value"], fact["locator"]
    except (KeyError, TypeError, json.JSONDecodeError) as error:
        raise StockInputError("HDMI ABI native mode fact is unavailable") from error
    if (type(address) is not int or not isinstance(locator, str) or not locator
            or address != policy["root"] + policy["ui_mode_offset"]):
        _fail("native mode fact differs from the checked policy reader")
    return dict(address=address, locator=locator, facts_sha256=hashlib.sha256(raw).hexdigest())


def _constant_bases(read, body):
    pending = {}
    result = []
    for ins in _body_instructions(read, body):
        if ins.mnemonic == "movw":
            pending[ins.operands[0].reg] = (ins.operands[1].imm, ins.address)
        elif ins.mnemonic == "movt" and ins.operands[0].reg in pending:
            low, first = pending.pop(ins.operands[0].reg)
            result.append(dict(value=low | (ins.operands[1].imm << 16),
                               instructions=[first, ins.address],
                               bytes=[read(first, 4).hex(), ins.bytes.hex()]))
        else:
            for register in ins.regs_access()[1]:
                pending.pop(register, None)
    return result


def _table_contract(firmware_id, body, read, assets, request):
    constants = _constant_bases(read, body)
    bases = [item["value"] for item in constants]
    expected_bases = assets["builder_table_bases"][firmware_id]
    _same(bases, expected_bases, "display builder table-load order")
    base_sites = {spec["name"]: item["instructions"][1]
                  for item, spec in zip(constants, assets["tables"])}

    instructions = {ins.address: ins for ins in _body_instructions(read, body)}

    def expect_sequence(start, expected, label):
        for offset, (mnemonic, operands) in enumerate(expected):
            ins = instructions.get(start + offset * 4)
            if ins is None or (ins.mnemonic, ins.op_str) != (mnemonic, operands):
                _fail(label + " native table load/store sequence changed")

    def immediate(value):
        return f"#{value}" if value < 10 else f"#{value:#x}"

    # Each table is a keyed record: the selector key is at row +0, and the
    # builder reads its payload fields from row +4 onward. Verify the actual
    # selector scaling, load displacement, and packet store for every field.
    bindings = {}
    source_fields = [("first_output", 4, 4, "r2"), ("bridge_format", 8, 0x0c, "r2"),
                     ("engine_format", 0x0c, 0x18, "r2"), ("source", 0x10, 0x28, "r2"),
                     ("graphic_route", 0x14, 0x3c, "r3")]
    source_sequence = []
    source_bindings = []
    for field, table_offset, packet_offset, value_register in source_fields:
        source_sequence.extend([
            ("ldr", "r2, [r4, #0x28]"),
            ("rsb", "r2, r2, r2, lsl #3"),
            ("add", f"{value_register}, r3, r2, lsl #2"),
            ("ldr", f"{value_register}, [{value_register}, {immediate(table_offset)}]"),
            ("str", f"{value_register}, [r5, {immediate(packet_offset)}]"),
        ])
        source_bindings.append((field, table_offset, packet_offset))
    expect_sequence(base_sites["source"] + 4, source_sequence, "source")
    bindings["source"] = source_bindings

    route_fields = [("first_format", 4, 0, "r2"), ("bridge_output", 8, 0x10, "r2"),
                    ("engine_output", 0x0c, 0x1c, "r2"), ("route", 0x10, 0x2c, "r3")]
    route_sequence = [("add", "r2, r1, r1, lsl #2"),
                      ("add", "r3, r3, r2, lsl #2")]
    route_bindings = []
    for field, table_offset, packet_offset, value_register in route_fields:
        route_sequence.extend([
            ("ldr", f"{value_register}, [r3, {immediate(table_offset)}]"),
            ("str", f"{value_register}, [r5]" if packet_offset == 0
             else f"{value_register}, [r5, {immediate(packet_offset)}]"),
        ])
        route_bindings.append((field, table_offset, packet_offset))
    expect_sequence(base_sites["route"] + 4, route_sequence, "route")
    bindings["route"] = route_bindings

    timing_fields = [("timing", 4, 0x24), ("graphic_mode", 8, 0x38)]
    expect_sequence(base_sites["timing"] + 4,
                    [("ldr", "r3, [r4, #0x24]"),
                     ("add", "r3, r2, r3, lsl #4"),
                     ("ldr", "r3, [r3, #4]"),
                     ("str", "r3, [r5, #0x24]")], "timing")
    expect_sequence(base_sites["timing"] + 0x4c,
                    [("ldr", "r3, [r4, #0x24]"),
                     ("add", "r2, r2, r3, lsl #4"),
                     ("ldr", "r3, [r2, #8]"),
                     ("str", "r3, [r5, #0x38]")], "timing graphic-mode")
    bindings["timing"] = timing_fields

    hardware_fields = [("first", 4, 0x30, "r0"), ("graphic_first", 8, 0x44, "r0"),
                       ("second", 0x0c, 0x34, "r3")]
    hardware_sequence = []
    hardware_bindings = []
    for field, table_offset, packet_offset, value_register in hardware_fields:
        hardware_sequence.extend([
            ("ldr", "r0, [r4, #0x34]"),
            ("add", f"{value_register}, r3, r0, lsl #4"),
            ("ldr", f"{value_register}, [{value_register}, {immediate(table_offset)}]"),
            ("str", f"{value_register}, [r5, {immediate(packet_offset)}]"),
        ])
        hardware_bindings.append((field, table_offset, packet_offset))
    expect_sequence(base_sites["hardware"] + 4, hardware_sequence, "hardware")
    bindings["hardware"] = hardware_bindings

    transition_fields = [("transition", 4, 0x4c)]
    expect_sequence(base_sites["transition"] + 4,
                    [("ldr", "r2, [r4, #0x28]"),
                     ("add", "r3, r3, r2, lsl #3"),
                     ("ldr", "r3, [r3, #4]"),
                     ("str", "r3, [r5, #0x4c]")], "transition")
    bindings["transition"] = transition_fields

    indices = {"source": request[5], "route": 2 if request[3] == 1 else None,
               "timing": request[4], "hardware": request[6], "transition": request[5]}
    proof = {}
    rows = {}
    for base, spec in zip(bases, assets["tables"]):
        index = indices[spec["name"]]
        if index != spec["index"]:
            _fail("fixed follow request selects a different " + spec["name"] + " row")
        address = base + index * spec["stride"]
        raw = read(address, spec["stride"])
        words = list(struct.unpack("<" + "I" * (spec["stride"] // 4), raw))
        if (raw.hex() != spec["hex"]
                or hashlib.sha256(raw).hexdigest() != spec["sha256"]
                or words != spec["words"]):
            _fail("selected " + spec["name"] + " mapping row changed")
        if words[0] != index:
            _fail("selected " + spec["name"] + " row key no longer matches its selector")
        if len(raw) > 128:
            _fail("table row exceeds the JSON binary-size limit")
        rows[spec["name"]] = dict(base=base, index=index, stride=spec["stride"],
                                  address=address, words=words, bytes=raw.hex(),
                                  sha256=hashlib.sha256(raw).hexdigest())
        proof[spec["name"]] = rows[spec["name"]]

    source, route = rows["source"]["words"][1:], rows["route"]["words"][1:]
    timing, hardware, transition = (rows[name]["words"][1:]
                                    for name in ("timing", "hardware", "transition"))
    bridge_mode, configuration_type, output_format = request[3], request[0], request[1]
    selected_route = 2 if bridge_mode == 1 else (0 if request[2] == 0 else 1)
    bridge_context = int(((output_format - 3) & 0xFFFFFFFF) > 1) if configuration_type == 0 else 0
    if configuration_type == 0 or configuration_type == 2:
        first_context = engine_context = 1
        if configuration_type == 2:
            bridge_context = 1
    else:
        first_context = engine_context = bridge_context = 0
    if output_format == 0:
        bridge_context = 1
    packet = dict(
        first_format=route[0], first_output=source[0], first_context=first_context,
        bridge_format=source[1], bridge_output=route[1], bridge_context=bridge_context,
        engine_format=source[2], engine_output=route[2], engine_context=engine_context,
        timing=timing[0], source=source[3], route=route[3],
        hardware_first=hardware[0], graphic_first=hardware[1], hardware_second=hardware[2],
        graphic=dict(mode=timing[1], route=source[4], enabled=int(bridge_mode == 1),
                     first=hardware[1], second=0 if bridge_mode == 1 else 1),
        transition=transition[0])
    packet["words"] = [
        packet["first_format"], packet["first_output"], packet["first_context"],
        packet["bridge_format"], packet["bridge_output"], packet["bridge_context"],
        packet["engine_format"], packet["engine_output"], packet["engine_context"],
        packet["timing"], packet["source"], packet["route"], packet["hardware_first"],
        packet["hardware_second"], packet["graphic"]["mode"], packet["graphic"]["route"],
        packet["graphic"]["enabled"], packet["graphic"]["first"], packet["graphic"]["second"],
        packet["transition"],
    ]
    if len(packet["words"]) != 20:
        _fail("derived native packet is not 20 words")
    for table, fields in bindings.items():
        proof[table]["loaded_fields"] = [
            dict(name=name, table_offset=table_offset, packet_offset=packet_offset)
            for name, table_offset, packet_offset in fields
        ]
    if selected_route != 2:
        _fail("follow request no longer selects native route 2")
    return dict(table_rows=proof, selected_route=selected_route,
                packet=packet, native_route_one_transition=assets["route_one_transition"])


def _route_transition_contract(firmware_id, body, read):
    if firmware_id == SOURCE:
        expected = [
            (0x208, "cmp", "r1, #1"), (0x20C, "moveq", "r3, #2"),
            (0x210, "streq", "r3, [r5, #0x4c]"), (0x218, "cmp", "r1, #2"),
            (0x228, "movw", "r3, #0xd974"),
        ]
    else:
        expected = [
            (0x208, "cmp", "r1, #1"), (0x20C, "beq", "#0x9748e0"),
            (0x224, "ldr", "r3, [r4, #0x1c]"), (0x228, "sub", "r3, r3, #3"),
            (0x22C, "cmp", "r3, #1"), (0x230, "movls", "r3, #3"),
            (0x234, "movhi", "r3, #2"), (0x238, "str", "r3, [r5, #0x4c]"),
        ]
    for offset, mnemonic, operands in expected:
        ins = _at(read, body, offset)
        if (ins.mnemonic, ins.op_str) != (mnemonic, operands):
            _fail("native route-one transition branch changed")
    if firmware_id != SOURCE:
        branch = _at(read, body, 0x20C)
        if branch.operands[0].imm != body["entry"] + 0x224:
            _fail("native route-one branch target changed")
    return dict(source_rule="route 1 stores 2", target_rule="unsigned output_format minus 3 <= 1 stores 3; otherwise 2",
                target_formats=[3, 4], follow_route=2)


def _validate_abi_constants(texts, assets):
    abi = assets["c_abi"]
    hdmi_c = re.sub(r"/\*.*?\*/|//[^\n]*", "", texts["decomp/mods/lib/screen/exr2/panel-mirror/hdmi_rec.c"], flags=re.S)
    _same(0x40, abi["DisplayConfigurationSelection"]["size_prefix_copy"],
          "DisplayConfigurationSelection copied prefix")
    _same(0x1c, abi["GraphicSelectionState"]["cache_size"], "graphic cache size")
    _same(abi["DisplayHardwarePacket"]["size"], 0x50, "DisplayHardwarePacket extent")
    _same(abi["DisplayHardwarePacket"]["transition"], 0x4c, "DisplayHardwarePacket transition offset")
    _same(abi["DisplayEngineContext"]["size"], 0x58, "DisplayEngineContext size")
    _same(abi["DisplayRuntimeContext"]["stride"], 0x58, "DisplayRuntimeContext target stride")
    _same(abi["HdmiRuntimeState"]["state"], 0x14, "HdmiRuntimeState state offset")

    expected_private = {
        "operation_preview_state": (
            r"struct hdmi_rec_movdc_state\s*\{\s*unsigned int words_000\[7\];\s*"
            r"unsigned int state;.*?unsigned int words_020\[28\];\s*"
            r"unsigned int display_reconfigured;.*?"
            r"unsigned int words_094\[\(FUJIMOD_HDMI_REC_MOVDC_TV_TYPE_OFFSET - 0x94\) / 4\];\s*"
            r"unsigned int tv_type;\s*unsigned int panel;\s*\}")
    }
    if not re.search(expected_private["operation_preview_state"], hdmi_c, re.S):
        _fail("HDMI operation-preview source view changed")
    return abi


def _validate_follow_source(text, expected):
    match = re.search(r"static const struct DisplaySelectionInput follow_request\s*=\s*\{([^}]+)\}", text)
    if not match:
        _fail("follow request declaration is missing")
    values = [_number(value.strip().rstrip("uU"), "follow request")
              for value in match.group(1).split(",") if value.strip()]
    _same(values, expected, "follow request")
    if not re.search(r"app_copy_bytes\(&hdmi_rec_follow_configuration,\s*&display_configuration_selection,\s*FUJIMOD_HDMI_REC_DISPLAY_CONFIGURATION_PREFIX_SIZE\)", text):
        _fail("follow configuration copied prefix changed")
    if not re.search(r"unsigned char cache\[FUJIMOD_HDMI_REC_GRAPHIC_CACHE_SIZE\]", text):
        _fail("follow graphic cache extent changed")
    for member in ("bridge_mode", "primary_registration", "configuration_word", "processing", "pending", "initialized"):
        if member not in text:
            _fail("follow body no longer uses checked field " + member)
    return values


def _validate_thunks(text, assets):
    expected_lines = {
        "record_build_display_config": "fm_hook_b record_build_display_config+0x128, hdmi_rec_format_thunk",
        "operation_start_through_4002": "fm_hook_insn operation_start_through_4002+0x288, hdmi_rec_movdc_thunk, 0xe1530002",
        "operation_start_preview_stage_4003": "fm_hook_insn operation_start_preview_stage_4003+0x1c0, hdmi_rec_movdc4003_thunk, 0xe3530000",
        "operation_start_extended_stage_4004": "fm_hook_insn operation_start_extended_stage_4004+0x21c, hdmi_rec_movdc4004_thunk, 0xe1530002",
        "s54_configure_auxiliary_profile_mode": "fm_hook_insn s54_configure_auxiliary_profile_mode+0x124, hdmi_rec_cold_thunk, 0xe594100c",
    }
    for line in expected_lines.values():
        if line not in text:
            _fail("source thunk site declaration changed: " + line.split()[1])
    required = (
        "mov r0, r3", "mov r1, r4", "mov r2, r6", "bl hdmi_rec_record_format",
        "bge record_build_display_config+FUJIMOD_HDMI_REC_RECORD_FORMAT_MAPPED_RESUME_OFFSET", "b record_build_display_config+FUJIMOD_HDMI_REC_RECORD_FORMAT_DEFAULT_RESUME_OFFSET",
        "bl hdmi_rec_movdc_start", "b operation_start_through_4002+FUJIMOD_HDMI_REC_THROUGH_4002_RESUME_OFFSET",
        "bl hdmi_rec_movdc_start_4003", "b operation_start_preview_stage_4003+FUJIMOD_HDMI_REC_PREVIEW_4003_RESUME_OFFSET",
        "bl hdmi_rec_movdc_start_4004", "b operation_start_extended_stage_4004+FUJIMOD_HDMI_REC_EXTENDED_4004_RESUME_OFFSET",
        "mov r0, r4", "bl hdmi_rec_cold_start", "ldr r1, [r4, #0xc]",
        "b s54_configure_auxiliary_profile_mode+FUJIMOD_HDMI_REC_SACLAC_COLD_RESUME_OFFSET",
    )
    for line in required:
        if line not in text:
            _fail("source thunk register or resume contract changed: " + line)
    source_sites = {}
    for name, spec in assets["hooks"].items():
        if name == "operation_start_through_4002":
            spec = spec[SOURCE]
        source_sites[name] = spec["site"]
    return dict(source_sites=source_sites)


def _memory_offsets(instructions, mnemonic, base):
    result = set()
    for ins in instructions:
        if ins.mnemonic != mnemonic or not ins.operands:
            continue
        operand = ins.operands[-1]
        if operand.type != capstone.arm.ARM_OP_MEM or ins.reg_name(operand.mem.base) != base:
            continue
        if operand.mem.index == 0:
            result.add(operand.mem.disp)
    return result


def _verify_abi_bodies(bodies, read, roots, assets):
    inspected = {}
    code = {name: _body_instructions(read, body) for name, body in bodies.items()}
    input_words = {0, 4, 8, 12, 16, 20, 24}
    output_words = {0, 4, 8, 12, 16, 20, 24}
    _same(_memory_offsets(code["display_read_selection"], "str", "r0") & output_words,
          output_words, "DisplaySelectionInput writer fields")
    _same(_memory_offsets(code["display_configure_mode_candidate"], "ldr", "r5") & input_words,
          input_words, "DisplaySelectionInput comparison fields")
    _same(_memory_offsets(code["display_store_configuration"], "ldr", "r1") & {0, 4, 8, 12, 16, 20},
          {0, 4, 8, 12, 16, 20}, "DisplaySelectionInput configuration fields")

    bound = {}
    def check(name, root_name, root_offset, register, instructions):
        body = bodies[name]
        sites = _expect_root(read, body, root_offset, register, roots[root_name]["address"])
        sites.extend(_expect(read, body, offset, mnemonic, operands)
                     for offset, mnemonic, operands in instructions)
        bound.setdefault(name, []).extend(sites)

    # Each field access is tied to a fresh materialization of the selected
    # root, not a coincidental displacement elsewhere in the function.
    registration = "display_set_primary_registration"
    for root_offset, access_offset, mnemonic, operands in (
            (0x10, 0x18, "ldr", "r3, [r3, #0x5c]"),
            (0x3c, 0x44, "ldr", "r0, [r3, #0x5c]"),
            (0x54, 0x60, "str", "r2, [r3, #0x5c]")):
        check(registration, "display_configuration_selection", root_offset, "r3",
              [(access_offset, mnemonic, operands)])
    _expect(read, bodies[registration], 0x5c, "mov", "r2, #0")
    check("display_read_selection", "display_configuration_selection", 8, "r3", [
        (0x30, "ldr", "r2, [r3, #0x2c]"), (0x34, "str", "r2, [r0, #0xc]"),
        (0x38, "ldr", "r2, [r3, #0x28]"), (0x3c, "str", "r2, [r0, #0x14]")])

    builder_stores = _memory_offsets(code["display_build_hardware_configuration"], "str", "r5")
    if 0x38 not in builder_stores or 0x4c not in builder_stores:
        _fail("hardware packet graphic or transition field stores changed")
    graphic_stores = _memory_offsets(code["display_update_context_config"], "str", "r3")
    graphic_instructions = []
    for index in range(5):
        source = "[r4]" if index == 0 else (f"[r4, #{index * 4}]" if index < 3 else f"[r4, #{index * 4:#x}]")
        graphic_instructions.extend([
            (0x28 if index == 0 else 0x38 + (index - 1) * 8, "ldr", f"r2, {source}"),
            (0x34 + index * 8, "str", f"r2, [r3, #{0xc + index * 4:#x}]")])
    check("display_update_context_config", "graphic_selection", 0x2c, "r3", graphic_instructions)

    check("display_engine_initialize", "display_engine_bank", 0x14, "r5", [
        (0x10, "mov", "r2, #0x58"), (0x1c, "mla", "r5, r2, r0, r5"),
        (0x20, "mov", "r0, r5"), (0x24, "mov", "r1, #0"),
        (0x38, "mov", "r3, #1"), (0x3c, "str", "r3, [r5, #0x14]")])
    check("display_engine1_configuration_word", "display_engine_bank", 8, "r3", [
        (0x10, "ldr", "r0, [r3, #0x58]")])
    check("display_engine_load_configuration", "display_engine_bank", 0x1c, "r7", [
        (0x10, "mov", "r3, #0x58"), (0x14, "mul", "r3, r3, r0"),
        (0x34, "str", "r0, [r7]"), (0x38, "str", "r0, [r7, #0x58]")])

    runtime_checks = {
        "display_save_context": (0x58, {0x54}),
        "display_request_update": (0x58, {0x0c, 0x10}),
        "display_queue_completion": (0x58, {0x54, 0x0c, 0x10}),
        "display_release_runtime": (0x58, {0x54}),
    }
    check("display_save_context", "display_runtime_bank", 0x1c, "r7", [
        (0x14, "mov", "r8, #0x58"), (0x18, "mul", "r8, r8, r0"),
        (0x24, "add", "r4, r8, r7"), (0x28, "ldrb", "r3, [r4, #0x54]")])
    check("display_request_update", "display_runtime_bank", 8, "r3", [
        (0x10, "mov", "r4, #0x58"), (0x14, "mla", "r4, r4, r0, r3"),
        (0x1c, "ldr", "r3, [r4, #0xc]"), (0x28, "streq", "r3, [r4, #0xc]"),
        (0x2c, "mov", "r3, #1"), (0x30, "str", "r3, [r4, #0x10]")])
    check("display_queue_completion", "display_runtime_bank", 0x10, "r3", [
        (0x18, "mov", "r4, #0x58"), (0x1c, "mla", "r4, r4, r0, r3"),
        (0x20, "ldrb", "r3, [r4, #0x54]"), (0x50, "ldr", "r3, [r4, #0x10]"),
        (0x5c, "streq", "r3, [r4, #0xc]")])
    check("display_release_runtime", "display_runtime_bank", 8, "r3", [
        (0x10, "mov", "r4, #0x58"), (0x14, "mla", "r4, r4, r0, r3"),
        (0x18, "ldrb", "r3, [r4, #0x54]"), (0x24, "strb", "r3, [r4, #0x54]")])
    check("hdmi_enter_active_state", "hdmi_runtime", 0x20, "r3", [
        (0x28, "mov", "r2, #7"), (0x2c, "str", "r2, [r3, #0x14]")])
    check("hdmi_update_feature", "hdmi_runtime", 8, "r3", [
        (0x10, "ldr", "r3, [r3, #0x14]"), (0x14, "cmp", "r3, #7")])
    inspected.update(dict(
        bound_instructions=bound, input_size=0x1c, input_fields=sorted(input_words),
        registration_offset=0x5c, packet_graphic_offset=0x38,
        packet_transition_offset=0x4c, graphic_configuration_offsets=sorted(graphic_stores),
        engine_stride=0x58, runtime_stride=0x58,
        runtime_fields={name: sorted(offsets) for name, (_, offsets) in runtime_checks.items()},
        hdmi_runtime_state_offset=0x14,
        roots={name: value["address"] for name, value in roots.items()}))
    return inspected


def _load_source_texts():
    texts = {}
    for relative in SOURCE_INPUTS:
        path = ROOT / relative
        if path.suffix in (".h", ".c", ".S"):
            texts[relative] = path.read_text()
    return texts


def _proof(firmware_id, assets):
    target, entry, rows, read = _read_rows(firmware_id, assets)
    if entry["source"]["sha256"] != assets["firmware_sha256"][firmware_id]:
        _fail("selected firmware SHA-256 changed")
    roots = {name: _root(firmware_id, name, rows.get(name), assets) for name in ROOT_NAMES}
    names = set(assets["hook_function_pins"]) | set(ABI_FUNCTIONS)
    bodies = {}
    for name in names:
        bodies[name] = _body(firmware_id, name, rows.get(name), read, assets,
                             pinned=True)
    hooks = _hook_contract(firmware_id, bodies, read, assets)
    policy = _policy_contract(firmware_id, bodies["ui_hdmi_allowed_in_current_mode"],
                              roots["frame_policy"], read, assets)
    native_mode = _native_mode(entry, policy)
    request = _validate_follow_source((MOD_DIR / "follow.c").read_text(), assets["follow_request"])
    table_proof = _table_contract(firmware_id, bodies["display_build_hardware_configuration"],
                                  read, assets, request)
    route_rule = _route_transition_contract(
        firmware_id, bodies["display_build_hardware_configuration"], read)
    abi = _verify_abi_bodies(bodies, read, roots, assets)
    try:
        preview_fields = qualify_preview_state_fields(firmware_id, bodies, rows, read, roots, assets)
    except PreviewStateContractError as error:
        raise StockInputError(str(error)) from error
    worker = _worker_contract_proof(firmware_id)
    texts = _load_source_texts()
    _validate_abi_constants(texts, assets)
    thunk_proof = _validate_thunks(texts["decomp/mods/lib/screen/exr2/panel-mirror/thunks.S"], assets)
    # The operation-preview state field map is per body: resolve the selected
    # body's map into the flat shape the header/test contract consume, so a
    # single body's offsets are never cross-read from a sibling.
    c_abi = dict(assets["c_abi"])
    c_abi["operation_preview_state"] = assets["c_abi"]["operation_preview_state"][firmware_id]
    return dict(schema=1, firmware_id=firmware_id,
                firmware_sha256=entry["source"]["sha256"],
                proof_kind="checked-source-contract" if firmware_id == SOURCE else "checked-target-contract",
                roots=roots, functions=bodies, policy=policy, native_mode=native_mode, hooks=hooks,
                abi=c_abi, abi_instructions=abi, preview_fields=preview_fields,
                worker_contract=worker,
                follow_request=request, builder=table_proof,
                route_one_transition=route_rule, source_thunks=thunk_proof,
                mode_address_macro=assets["mode_macro"],
                limits=assets["limitations"])


def _worker_contract_proof(firmware_id):
    """Include the checked fixed-channel worker contract in the ABI proof."""
    try:
        proof = worker_contract.qualify(firmware_id)
    except (ValueError, KeyError, IndexError, OSError) as error:
        raise StockInputError("HDMI ABI worker contract refused: " + str(error)) from error
    if proof.get("firmware_id") != firmware_id:
        _fail("worker contract selected a different firmware")
    return proof


def _hex(value):
    return f"0x{value:08x}"


def _header(proof):
    roots = proof["roots"]
    abi = proof["abi"]
    policy = proof["policy"]
    hooks = proof["hooks"]
    names = {
        "FIRMWARE_ID": f'"{proof["firmware_id"]}"',
        "FIRMWARE_SHA256": f'"{proof["firmware_sha256"]}"',
        "FRAME_POLICY_ADDRESS": _hex(roots["frame_policy"]["address"]),
        "FRAME_POLICY_UI_MODE_OFFSET": _hex(policy["ui_mode_offset"]),
        "FRAME_POLICY_INHIBIT_OFFSET": _hex(policy["inhibit_offset"]),
        "OPERATION_PREVIEW_STATE_ADDRESS": _hex(roots["operation_preview_state"]["address"]),
        "DISPLAY_CONFIGURATION_ADDRESS": _hex(roots["display_configuration_selection"]["address"]),
        "DISPLAY_ENGINE_BANK_ADDRESS": _hex(roots["display_engine_bank"]["address"]),
        "DISPLAY_RUNTIME_BANK_ADDRESS": _hex(roots["display_runtime_bank"]["address"]),
        "GRAPHIC_SELECTION_ADDRESS": _hex(roots["graphic_selection"]["address"]),
        "HDMI_RUNTIME_ADDRESS": _hex(roots["hdmi_runtime"]["address"]),
        "DISPLAY_BRIDGE_MODE_OFFSET": _hex(abi["DisplayConfigurationSelection"]["bridge_mode"]),
        "POLICY_KEY_OFFSET": _hex(abi["frame_policy"]["current_setting_word"]),
        "POLICY_KEY_STATE_OFFSET": _hex(abi["frame_policy"]["sub_8"]),
        "MOVDC_STATE_OFFSET": _hex(abi["operation_preview_state"]["state"]),
        "MOVDC_DISPLAY_RECONFIGURED_OFFSET": _hex(abi["operation_preview_state"]["display_reconfigured"]),
        "MOVDC_TV_TYPE_OFFSET": _hex(abi["operation_preview_state"]["tv_type"]),
        "MOVDC_PANEL_OFFSET": _hex(abi["operation_preview_state"]["panel"]),
        "DISPLAY_CONFIGURATION_PREFIX_SIZE": _hex(abi["DisplayConfigurationSelection"]["size_prefix_copy"]),
        "DISPLAY_PRIMARY_REGISTRATION_OFFSET": _hex(abi["DisplayConfigurationSelection"]["primary_registration"]),
        "DISPLAY_HARDWARE_CONFIGURATION_OFFSET": _hex(abi["DisplayConfigurationSelection"]["hardware_configuration"]),
        "DISPLAY_SELECTION_INPUT_SIZE": _hex(abi["DisplaySelectionInput"]["size"]),
        "DISPLAY_HARDWARE_PACKET_SIZE": _hex(abi["DisplayHardwarePacket"]["size"]),
        "DISPLAY_HARDWARE_PACKET_GRAPHIC_OFFSET": _hex(abi["DisplayHardwarePacket"]["graphic"]),
        "DISPLAY_HARDWARE_PACKET_TRANSITION_OFFSET": _hex(abi["DisplayHardwarePacket"]["transition"]),
        "DISPLAY_ENGINE_STRIDE": _hex(abi["DisplayEngineContext"]["size"]),
        "DISPLAY_RUNTIME_STRIDE": _hex(abi["DisplayRuntimeContext"]["stride"]),
        "RUNTIME_PROCESSING_OFFSET": _hex(abi["DisplayRuntimeContext"]["processing"]),
        "RUNTIME_PENDING_OFFSET": _hex(abi["DisplayRuntimeContext"]["pending"]),
        "RUNTIME_INITIALIZED_OFFSET": _hex(abi["DisplayRuntimeContext"]["initialized"]),
        "GRAPHIC_CONFIGURATION_OFFSET": _hex(abi["GraphicSelectionState"]["configuration"]),
        "GRAPHIC_CACHE_SIZE": _hex(abi["GraphicSelectionState"]["cache_size"]),
        "HDMI_RUNTIME_STATE_OFFSET": _hex(abi["HdmiRuntimeState"]["state"]),
        "RECORD_FORMAT_SITE_OFFSET": _hex(hooks["record_build_display_config"]["site"]),
        "RECORD_FORMAT_DEFAULT_RESUME_OFFSET": _hex(hooks["record_build_display_config"]["default_resume_offset"]),
        "RECORD_FORMAT_MAPPED_RESUME_OFFSET": _hex(hooks["record_build_display_config"]["mapped_resume_offset"]),
        "THROUGH_4002_COMPARE_OFFSET": _hex(hooks["operation_start_through_4002"]["site"]),
        "THROUGH_4002_RESUME_OFFSET": _hex(hooks["operation_start_through_4002"]["resume_offset"]),
        "PREVIEW_4003_COMPARE_OFFSET": _hex(hooks["operation_start_preview_stage_4003"]["site"]),
        "PREVIEW_4003_RESUME_OFFSET": _hex(hooks["operation_start_preview_stage_4003"]["resume_offset"]),
        "EXTENDED_4004_COMPARE_OFFSET": _hex(hooks["operation_start_extended_stage_4004"]["site"]),
        "EXTENDED_4004_RESUME_OFFSET": _hex(hooks["operation_start_extended_stage_4004"]["resume_offset"]),
        "SACLAC_COLD_SITE_OFFSET": _hex(hooks["s54_configure_auxiliary_profile_mode"]["site"]),
        "SACLAC_COLD_RESUME_OFFSET": _hex(hooks["s54_configure_auxiliary_profile_mode"]["resume_offset"]),
    }
    lines = ["/* Generated by lib/screen/exr2/panel-mirror/generate.py; do not edit. */",
             "#ifndef HDMI_REC_ABI_GENERATED_H", "#define HDMI_REC_ABI_GENERATED_H"]
    lines.extend(f"#define FUJIMOD_HDMI_REC_{name} {value}" for name, value in names.items())
    lines.append("#define FUJIMOD_HDMI_REC_MODE_ADDRESS FUJIMOD_NATIVE_MODE_ADDRESS")
    lines.extend(["", "#endif", ""])
    return "\n".join(lines)


def generate(out, firmware_id):
    if firmware_id not in TARGETS:
        _fail("generation is unsupported for selected firmware")
    assets = _load_assets()
    target = json.loads((ROOT / "decomp/mods/targets" / (firmware_id + ".json")).read_text())
    entry = registry.load(firmware_id)
    before = _input_snapshot(firmware_id, target, entry)
    proof = _proof(firmware_id, assets)
    after = _input_snapshot(firmware_id, target, entry)
    if before != after:
        _fail("evidence inputs changed during generation")
    proof["inputs"] = after
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    (out / "hdmi_rec_abi.generated.h").write_text(_header(proof))
    (out / "hdmi_rec_abi.generated.json").write_text(
        json.dumps(proof, sort_keys=True, indent=2) + "\n")
    return after


if __name__ == "__main__":
    run_generator(generate)
