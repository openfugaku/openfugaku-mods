#!/usr/bin/env python3
"""Generate opacity ABI constants from checked stock bodies and selected maps."""
import hashlib
import json
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[6]

from decomp.tools import stock_symbols
from decomp.tools import mod_port
from decomp.tools import mod_symbols
from tools import firmware_registry as registry
from tools import function_bounds
from tools.bringup.locators import compositor_layout, menu_layout, screen_cache_hooks
from tools.bringup.locators.corpus import Corpus
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, run_generator
from tools import stock_facts


SOURCE = "x70-110"
TARGETS = {SOURCE, "xe2-411", "xe2s-111"}
FUNCTIONS = (
    "vglib_configure_display",
    "display_write_selected_range",
    "display_write_range_packet",
    "display_set_primary_enabled",
    "menu_cursor_dispatch_event",
    "ui_menu_get_cursor_field_1368",
    "ui_initialize_frame_policy_and_categories",
    "ui_build_display_selection_commands",
)
DATA = (
    "frame_policy",
    "display_configuration_selection",
    "display_saved_bank",
    "menu_cursor",
)
SOURCE_INPUTS = (
    "decomp/mods/lib/screen/exr2/overlay-opacity/assets.json",
    "decomp/mods/lib/screen/exr2/overlay-opacity/generate.py",
    "decomp/mods/lib/screen/exr2/overlay-opacity/lib.json",
    "decomp/mods/lib/screen/exr2/overlay-opacity/overlay_opacity.c",
    "decomp/mods/lib/screen/exr2/compositor.c",
    "decomp/mods/lib/screen/include/x70_compositor.h",
    "decomp/mods/lib/screen/exr2/lib.json",
    "decomp/mods/lib/resources/native_state_inputs.py",
    "decomp/mods/lib/resources/native-state/assets.json",
    "decomp/mods/lib/resources/native-state/generate.py",
    "decomp/mods/lib/screen-cache/screen_cache.c",
)
ABI = {
    "rec_mode_value": 3,
    "range_packet_size": 12,
    "range_alpha_byte": 10,
    "primary_flags_mask": 1,
    "frame_policy_rec_mode_offset": 0xce08,
    "menu_cursor_active_offset": 0x1368,
    "selected_bridge_mode_offset": 0x2c,
    "selected_primary_source_offset": 0x10,
}


def _fail(message):
    raise StockInputError("Overlay-opacity " + message)


def _same(actual, expected, label):
    if actual != expected:
        _fail(label + " differs from checked stock code")


def _hex(value):
    return f"0x{value:08x}u"


def _ranges(row, side, name):
    try:
        value = json.loads(row.get(side + "_ranges", ""))
    except (TypeError, json.JSONDecodeError) as error:
        raise StockInputError("Overlay-opacity " + name + " has no complete mapped body") from error
    if (not isinstance(value, list) or not value
            or any(type(span) is not list or len(span) != 2
                   or type(span[0]) is not int or type(span[1]) is not int
                   or span[0] & 3 or span[1] <= span[0]
                   or (span[1] - span[0]) & 3
                   for span in value)
            or any(left[1] > right[0] for left, right in zip(value, value[1:]))):
        _fail(name + " body ranges are incomplete or unordered")
    return value


def _body(view, row, side, name):
    if row.get("kind") != "function":
        _fail(name + " is not mapped as a function")
    try:
        entry = int(row[side + "_address"], 0)
    except (KeyError, TypeError, ValueError) as error:
        raise StockInputError("Overlay-opacity " + name + " is not located") from error
    unit = row.get("other_unit" if side == "other" else "x70_unit", "main")
    if unit != "main":
        _fail(name + " is not located in the main stock unit")
    ranges = _ranges(row, side, name)
    try:
        actual_ranges = [list(span) for span in view.function_ranges(entry)]
    except (ValueError, KeyError, IndexError) as error:
        raise StockInputError("Overlay-opacity " + name + " has no complete corpus body") from error
    _same(actual_ranges, ranges, name + " body extent")
    raw = b"".join(view.read(lo, hi - lo) for lo, hi in ranges)
    digest = hashlib.sha256(raw).hexdigest()
    expected = row.get(side + "_sha256")
    if expected and digest != expected:
        _fail(name + " bytes disagree with the selected symbol map")
    instructions = [ins for lo, hi in ranges for ins in view.instructions(lo, hi - lo)]
    if not instructions or instructions[0].address != entry:
        _fail(name + " body does not begin at its mapped entry")
    return dict(entry=entry, ranges=ranges, size=len(raw), sha256=digest,
                tier=row.get("tier"), instructions=instructions)


def _mapped_rows(firmware_id):
    target, stocks, selected_rows, all_rows = mod_port.load_target(firmware_id)
    if target.get("name") != firmware_id or target.get("firmware") != firmware_id:
        _fail("selected target identity differs")
    entry = registry.load(firmware_id)
    if target.get("firmware_sha256") != entry["source"]["sha256"]:
        _fail("selected firmware hash differs from registry")
    if firmware_id == SOURCE:
        reviewed_rows = selected_rows
    else:
        try:
            reviewed_rows, _ = mod_symbols.load_map(mod_symbols.ledger_map(entry), entry)
        except (ValueError, KeyError, OSError) as error:
            raise StockInputError("Overlay-opacity reviewed target symbol map is unavailable: " + str(error)) from error
    return target, stocks, selected_rows, reviewed_rows, entry


def _symbol_row(firmware_id, selected_rows, reviewed_rows, name, kind):
    selected = selected_rows.get(name)
    reviewed = reviewed_rows.get(name)
    if kind == "data":
        if selected is None:
            _fail("selected symbol/facts map lacks " + name)
        if selected.get("kind") != kind:
            _fail(name + " has the wrong kind in selected symbol/facts map")
        selected_unit = selected.get("other_unit", "main")
        if selected_unit != "main":
            _fail(name + " is not selected from the main stock unit")
        try:
            selected_address = int(selected["other_address"], 0)
        except (KeyError, TypeError, ValueError) as error:
            raise StockInputError("Overlay-opacity data symbol is not located: " + name) from error
        if reviewed is not None:
            if reviewed.get("kind") != "data" or int(reviewed["other_address"], 0) != selected_address:
                _fail(name + " selected facts and reviewed symbol maps disagree")
        return selected, selected_address
    row = reviewed if firmware_id != SOURCE else selected
    if row is None or row.get("kind") != "function":
        _fail("reviewed function map lacks " + name)
    if selected is not None:
        if selected.get("kind") != "function" or selected.get("other_unit", "main") != "main":
            _fail(name + " has a conflicting selected function mapping")
        if int(selected["other_address"], 0) != int(row["other_address"], 0):
            _fail(name + " selected facts and reviewed symbol maps disagree")
    return row, int(row["other_address"], 0)


def _function(view_source, view_target, row, firmware_id, name):
    source = _body(view_source, row, "x70", name)
    target = _body(view_target, row, "other", name)
    if firmware_id == SOURCE and source["sha256"] != target["sha256"]:
        _fail("source function mapping is not self-consistent: " + name)
    return dict(source={key: value for key, value in source.items() if key != "instructions"},
                target={key: value for key, value in target.items() if key != "instructions"}), \
        source["instructions"], target["instructions"]


def _memory_target(view, ins, before):
    if len(ins.operands) != 2 or ins.operands[1].type != 3:
        return None
    memory = ins.operands[1].mem
    base_name = view.register(ins, memory.base)
    if base_name not in before:
        return None
    address = before[base_name][0] + memory.disp
    if memory.index:
        index_name = view.register(ins, memory.index)
        if index_name not in before:
            return None
        address += before[index_name][0] << ins.operands[1].shift.value
    return address


def _flow(view, entry):
    result = []
    for lo, hi in view.function_ranges(entry):
        result.extend(view.dataflow(lo, hi - lo))
    return result


def _source_compositor(view, rows):
    try:
        apply = _symbol_row(SOURCE, rows, rows, "display_apply_saved_state", "function")[1]
        display = compositor_layout._display_contexts(view, apply)
        functions = {name: _symbol_row(SOURCE, rows, rows, name, "function")[1]
                     for name in compositor_layout.DISPLAY_FUNCTIONS}
        snapshot = compositor_layout._snapshot_fields(view, functions)
    except (ValueError, KeyError, IndexError) as error:
        raise StockInputError("Overlay-opacity source compositor contract is unavailable: " + str(error)) from error
    if display["banks"]["saved"]["stride"] != 0x1a4:
        _fail("source saved-display context stride differs")
    if snapshot["saved_window"]["alpha_base"] != 0xa4:
        _fail("source window alpha base differs")
    return dict(display=display["banks"], sites=display["sites"], snapshot_fields=snapshot)


def _target_compositor(firmware_id):
    try:
        return compositor_layout.locate(firmware_id)
    except (ValueError, KeyError, IndexError) as error:
        raise StockInputError("Overlay-opacity compositor proof is unavailable: " + str(error)) from error


def _configure_contract(firmware_id):
    try:
        proof = (screen_cache_hooks.locate_source() if firmware_id == SOURCE
                 else screen_cache_hooks.locate(firmware_id))
    except (ValueError, KeyError, IndexError) as error:
        raise StockInputError("Overlay-opacity configure-display contract is unavailable: " + str(error)) from error
    side = proof.get("target", proof["source"])
    configure = side["configure_display"]
    return dict(proof_kind=proof.get("proof_kind", "checked-configure-display-contract"),
                caller=proof.get("caller"), body=configure,
                locator="tools/bringup/locators/screen_cache_hooks.py",
                call_counts=proof.get("call_counts"),
                complete_instruction_contracts=proof.get("complete_instruction_contracts"))


def _configure_selected_range(view, configure, selected_range_entry):
    entry = configure["entry"]
    instructions = [ins for lo, hi in view.function_ranges(entry)
                    for ins in view.instructions(lo, hi - lo)]
    calls = [index for index, ins in enumerate(instructions)
             if ins.mnemonic == "bl" and ins.operands
             and ins.operands[0].type == 2 and ins.operands[0].imm == selected_range_entry]
    if len(calls) != 1:
        _fail("configure_display does not contain one selected-range call")
    index = calls[0]
    if index < 3:
        _fail("configure_display selected-range call argument setup is truncated")
    args = instructions[index - 3:index]
    if ([(ins.mnemonic, ins.op_str) for ins in args[:2]] !=
            [("mov", "r0, #1"), ("mov", "r1, #0")]
            or args[2].mnemonic != "add" or args[2].op_str != "r2, r4, #0x5c"):
        _fail("configure_display selected-range call is not group 1/item 0")
    return dict(ordinal_for_selected_range=1, count_for_selected_range=len(calls),
                site=instructions[index].address,
                target=selected_range_entry,
                arguments=[dict(address=ins.address, mnemonic=ins.mnemonic,
                                operands=ins.op_str, bytes_le=bytes(ins.bytes).hex())
                           for ins in args])


def _selected_range_contract(view, entry, selected_root, range_writer_entry):
    code = [ins for lo, hi in view.function_ranges(entry)
            for ins in view.instructions(lo, hi - lo)]
    flow = _flow(view, entry)
    selector_loads = {}
    for ins, before, _after in flow:
        if ins.mnemonic != "ldr":
            continue
        address = _memory_target(view, ins, before)
        if address == selected_root + ABI["selected_bridge_mode_offset"]:
            selector_loads.setdefault("bridge_mode", []).append(ins)
        if address == selected_root + ABI["selected_primary_source_offset"]:
            selector_loads.setdefault("primary_source", []).append(ins)
    if {key: len(value) for key, value in selector_loads.items()} != {
            "bridge_mode": 1, "primary_source": 1}:
        _fail("selected-range body does not uniquely load both selected-engine fields")
    bridge = selector_loads["bridge_mode"][0]
    primary = selector_loads["primary_source"][0]
    bridge_at = next(i for i, ins in enumerate(code) if ins.address == bridge.address)
    primary_at = next(i for i, ins in enumerate(code) if ins.address == primary.address)
    if (code[bridge_at + 1].mnemonic != "cmp"
            or code[bridge_at + 1].op_str != f"{bridge.reg_name(bridge.operands[0].reg)}, #0"):
        _fail("selected bridge-mode field is not checked as an engine selector")
    if (primary_at + 2 >= len(code)
            or code[primary_at + 1].mnemonic != "rsbs"
            or code[primary_at + 1].op_str != f"r0, {primary.reg_name(primary.operands[0].reg)}, #1"):
        _fail("selected primary-source field does not invert the native source selector")

    alpha_loads = [ins for ins in code if ins.mnemonic == "ldrb" and ins.op_str == "r2, [r2, #0xa]"]
    packet_stores = [ins for ins in code if ins.mnemonic == "strb" and ins.op_str == "r2, [fp, #-6]"]
    packet_frames = [ins for ins in code if ins.mnemonic == "sub" and ins.op_str == "sp, sp, #0x10"]
    packet_pointers = [ins for ins in code if ins.mnemonic == "sub" and ins.op_str == "r3, fp, #0x10"]
    writer_calls = [ins for ins in code if ins.mnemonic == "bl" and ins.operands
                    and ins.operands[0].type == 2 and ins.operands[0].imm == range_writer_entry]
    if not (len(alpha_loads) == len(packet_stores) == len(packet_frames)
            == len(packet_pointers) == len(writer_calls) == 1):
        _fail("selected-range body no longer copies alpha byte 10 into the 12-byte range packet")
    if packet_stores[0].address != alpha_loads[0].address + 4:
        _fail("selected-range body does not immediately preserve the loaded alpha byte")
    call = writer_calls[0]
    call_at = next(i for i, ins in enumerate(code) if ins.address == call.address)
    if call_at < 3 or [(ins.mnemonic, ins.op_str) for ins in code[call_at - 3:call_at]] != [
            ("mov", "r1, ip"), ("mov", "r2, r3"), ("sub", "r3, fp, #0x10")]:
        _fail("selected-range writer arguments differ")
    return dict(selected_engine=dict(bridge_mode_offset=ABI["selected_bridge_mode_offset"],
                                     primary_source_offset=ABI["selected_primary_source_offset"],
                                     loads=[bridge.address, primary.address],
                                     source_formula="bridge_mode != 0 selects engine 0; otherwise engine = 1 - primary_source"),
                packet=dict(size=ABI["range_packet_size"], alpha_byte=ABI["range_alpha_byte"],
                            alpha_load=alpha_loads[0].address,
                            packet_store=packet_stores[0].address,
                            packet_pointer=packet_pointers[0].address,
                            writer_call=call.address))


def _primary_flags_contract(view, entry, saved_base, context_stride):
    code = [ins for lo, hi in view.function_ranges(entry)
            for ins in view.instructions(lo, hi - lo)]
    pairs = []
    for i in range(len(code) - 1):
        low, high = code[i:i + 2]
        if (low.mnemonic == "movw" and high.mnemonic == "movt"
                and low.operands[0].type == high.operands[0].type == 1
                and low.reg_name(low.operands[0].reg) == high.reg_name(high.operands[0].reg)):
            value = low.operands[1].imm | (high.operands[1].imm << 16)
            if value == saved_base:
                pairs.append((i, low.reg_name(low.operands[0].reg)))
    if len(pairs) != 1:
        _fail("primary-flags setter does not uniquely bind display_saved_bank")
    pair_index, base_register = pairs[0]
    if pair_index < 3:
        _fail("primary-flags context stride sequence is truncated")
    stride, multiply = code[pair_index - 2:pair_index]
    if (stride.mnemonic != "mov" or stride.op_str != f"ip, #{context_stride:#x}"
            or multiply.mnemonic != "mul" or multiply.op_str != "ip, ip, r0"):
        _fail("primary-flags setter does not index contexts by the proved stride")
    accesses = []
    for i, ins in enumerate(code):
        if ins.mnemonic not in ("ldrb", "strb") or len(ins.operands) != 2 or ins.operands[1].type != 3:
            continue
        mem = ins.operands[1].mem
        base = ins.reg_name(mem.base)
        index = ins.reg_name(mem.index)
        if ({base, index} == {base_register, "ip"} and not mem.disp):
            accesses.append((i, ins))
    if not any(ins.mnemonic == "ldrb" for _, ins in accesses) or not any(
            ins.mnemonic == "strb" for _, ins in accesses):
        _fail("primary-flags setter does not read and write the first byte of the selected context")
    bit_ops = [ins for ins in code if ins.mnemonic in ("bfc", "bfi")
               and len(ins.operands) >= 3 and ins.operands[-2].type == 2
               and ins.operands[-2].imm == 0 and ins.operands[-1].type == 2
               and ins.operands[-1].imm == 1]
    if not bit_ops:
        _fail("primary-flags setter does not isolate bit zero")
    return dict(offset=0, mask=1, context_stride=context_stride,
                base_pair=[code[pair_index].address, code[pair_index + 1].address],
                base_register=base_register,
                access_sites=[ins.address for _, ins in accesses],
                effective_address="saved-bank base plus context_stride * engine index",
                bit_operations=[dict(address=ins.address, mnemonic=ins.mnemonic,
                                     operands=ins.op_str) for ins in bit_ops])


def _menu_active_contract(view, dispatch_entry, getter_entry, menu_base, source_offset):
    stores = []
    for ins, before, _after in _flow(view, dispatch_entry):
        if not ins.mnemonic.startswith("str"):
            continue
        if _memory_target(view, ins, before) != menu_base + source_offset:
            continue
        source = view.register(ins, ins.operands[0].reg)
        value = before.get(source)
        if value is not None:
            stores.append(dict(address=ins.address, value=value[0], mnemonic=ins.mnemonic))
    if 1 not in [row["value"] for row in stores] or 0 not in [row["value"] for row in stores]:
        _fail("menu cursor dispatcher does not set and clear the active field")
    reads = []
    for ins, before, _after in _flow(view, getter_entry):
        if ins.mnemonic.startswith("ldr") and _memory_target(view, ins, before) == menu_base + source_offset:
            reads.append(ins)
    if len(reads) != 1:
        _fail("menu cursor getter does not uniquely read the active field")
    return dict(offset=source_offset, width=4, dispatch_stores=stores,
                getter_read=reads[0].address)


def _mode_contract(view, initializer_entry, consumer_entry, frame_base, source_offset):
    initialized = []
    for ins, before, _after in _flow(view, initializer_entry):
        if not ins.mnemonic.startswith("str"):
            continue
        if ins.operands[0].type != 1:
            continue
        value = before.get(view.register(ins, ins.operands[0].reg))
        if value is None or value[0] != 1:
            continue
        location = _memory_target(view, ins, before)
        if location is not None and location >= frame_base:
            initialized.append((location - frame_base, ins.address, ins.mnemonic))
    # Only the exact byte/word location that the paired consumer compares as
    # REC and playback is retained; unrelated initialization stores are ignored.
    loads = []
    consumer_code = [ins for lo, hi in view.function_ranges(consumer_entry)
                     for ins in view.instructions(lo, hi - lo)]
    for ins, before, _after in _flow(view, consumer_entry):
        if ins.mnemonic not in ("ldr", "ldrb"):
            continue
        location = _memory_target(view, ins, before)
        if location is None or location < frame_base:
            continue
        destination = view.register(ins, ins.operands[0].reg)
        comparisons = []
        at = next(i for i, candidate in enumerate(consumer_code) if candidate.address == ins.address)
        for candidate in consumer_code[at + 1:at + 4]:
            if candidate.mnemonic == "cmp" and candidate.operands[0].type == 1 \
                    and view.register(candidate, candidate.operands[0].reg) == destination \
                    and candidate.operands[1].type == 2:
                comparisons.append(candidate.operands[1].imm)
                break
            if destination in {view.register(candidate, reg) for reg in candidate.regs_access()[1]}:
                break
        if comparisons:
            loads.append((location - frame_base, ins.address, comparisons[0]))
    offsets = {offset for offset, _site, _mnemonic in initialized}
    rec_offsets = {offset for offset, _site, value in loads if value == ABI["rec_mode_value"]}
    if len(offsets & rec_offsets) != 1:
        _fail("frame-policy initializer and REC-mode consumer do not identify one shared field")
    mode_offset = next(iter(offsets & rec_offsets))
    if mode_offset != source_offset and view.entry["id"] == SOURCE:
        _fail("X70 frame-policy code differs from its asserted field offset")
    checks = {value for offset, _site, value in loads if offset == mode_offset}
    if ABI["rec_mode_value"] not in checks or 7 not in checks:
        _fail("frame-policy consumer does not distinguish REC and the alternate mode")
    return dict(offset=mode_offset,
                initializer_stores=[dict(address=site, mnemonic=mnemonic, value=1)
                                     for offset, site, mnemonic in initialized if offset == mode_offset],
                consumer_loads=[dict(address=site, compared_value=value)
                                for offset, site, value in loads if offset == mode_offset],
                rec_value=ABI["rec_mode_value"], compared_values=sorted(checks))


def _native_state_mode(entry, frame_base, mode):
    facts_path = stock_facts.firmware_file(entry, "facts.json")
    try:
        raw = facts_path.read_bytes()
        document = json.loads(raw)
        fact = document["facts"]["ui_mode"]
        address = fact["value"]
        locator = fact["locator"]
    except (OSError, json.JSONDecodeError, KeyError, TypeError) as error:
        raise StockInputError("Overlay-opacity native-state mode address is unavailable") from error
    if type(address) is not int or not isinstance(locator, str) or not locator:
        _fail("native-state mode address fact is not a located integer")
    if address != frame_base + mode["offset"]:
        _fail("native-state mode address differs from the initializer/consumer field")
    return dict(address=address, locator=locator,
                facts_sha256=hashlib.sha256(raw).hexdigest(),
                agrees_with_frame_policy=True)


def _target_proof(firmware_id):
    _target, _stocks, selected_rows, reviewed_rows, entry = _mapped_rows(firmware_id)
    source_view = Corpus(SOURCE)
    target_view = Corpus(firmware_id)
    roots = {}
    for name in DATA:
        row, address = _symbol_row(firmware_id, selected_rows, reviewed_rows, name, "data")
        roots[name] = dict(address=address, unit=row.get("other_unit", "main"), kind="data")
    bodies = {}
    for name in FUNCTIONS:
        row, _address = _symbol_row(firmware_id, selected_rows, reviewed_rows, name, "function")
        pin, _source_code, _target_code = _function(source_view, target_view, row, firmware_id, name)
        bodies[name] = pin
    try:
        comp = _target_compositor(firmware_id)
        hooks = _configure_contract(firmware_id)
        rec_enum = menu_layout.enum_names(target_view, "UI_MODE_REC")
    except (ValueError, KeyError, IndexError) as error:
        raise StockInputError("Overlay-opacity target evidence is unavailable: " + str(error)) from error
    if rec_enum.get("UI_MODE_REC") != ABI["rec_mode_value"]:
        _fail("target UI_MODE_REC enum differs from the opacity policy")
    display = comp["display"]["target"]
    stride = display["saved"]["stride"]
    if stride != 0x1a4:
        _fail("target saved display context stride differs from the compositor proof")
    snapshot_fields = comp.get("snapshot_fields")
    if not isinstance(snapshot_fields, dict):
        _fail("target saved window alpha proof is unavailable")
    saved_window = snapshot_fields.get("saved_window")
    if not isinstance(saved_window, dict) or saved_window.get("alpha_base") != 0xa4:
        _fail("target saved stock-window alpha base differs from the compositor proof")
    configure_binding = _configure_selected_range(
        target_view, hooks["body"], bodies["display_write_selected_range"]["target"]["entry"])
    selected = _selected_range_contract(
        target_view, bodies["display_write_selected_range"]["target"]["entry"],
        roots["display_configuration_selection"]["address"],
        bodies["display_write_range_packet"]["target"]["entry"])
    primary = _primary_flags_contract(
        target_view, bodies["display_set_primary_enabled"]["target"]["entry"],
        roots["display_saved_bank"]["address"], stride)
    cursor = _menu_active_contract(
        target_view, bodies["menu_cursor_dispatch_event"]["target"]["entry"],
        bodies["ui_menu_get_cursor_field_1368"]["target"]["entry"],
        roots["menu_cursor"]["address"], ABI["menu_cursor_active_offset"])
    mode = _mode_contract(
        target_view, bodies["ui_initialize_frame_policy_and_categories"]["target"]["entry"],
        bodies["ui_build_display_selection_commands"]["target"]["entry"],
        roots["frame_policy"]["address"], ABI["frame_policy_rec_mode_offset"])
    native_mode = _native_state_mode(entry, roots["frame_policy"]["address"], mode)
    return dict(firmware_id=firmware_id, firmware_sha256=entry["source"]["sha256"],
                proof_kind="checked-target-abi", bindings=roots, bodies=bodies,
                configure_display=dict(locator=hooks["locator"], body=hooks["body"],
                                       selected_range_call=configure_binding),
                compositor=dict(target=comp["display"]["target"],
                                saved_window=snapshot_fields,
                                range_packet=comp["proofs"]["display_functions"]["display_write_range_packet"]["target"]),
                saved_range_alpha_base_offset=saved_window["alpha_base"],
                selected_engine=selected["selected_engine"],
                range_packet=selected["packet"],
                primary_flags=primary, menu_cursor_active=cursor,
                frame_policy_mode=mode, native_state_mode=native_mode,
                rec_enum=dict(name="UI_MODE_REC", value=ABI["rec_mode_value"],
                                                       cases=rec_enum),
                limits="Static complete-body and selected-map proof. It does not establish runtime menu visibility or opacity behavior.")


def _source_proof():
    _target, _stocks, selected_rows, reviewed_rows, entry = _mapped_rows(SOURCE)
    view = Corpus(SOURCE)
    roots = {}
    for name in DATA:
        row, address = _symbol_row(SOURCE, selected_rows, reviewed_rows, name, "data")
        roots[name] = dict(address=address, unit=row.get("other_unit", "main"), kind="data")
    bodies = {}
    for name in FUNCTIONS:
        row, _address = _symbol_row(SOURCE, selected_rows, reviewed_rows, name, "function")
        pin, _source_code, _target_code = _function(view, view, row, SOURCE, name)
        bodies[name] = pin
    try:
        hooks = _configure_contract(SOURCE)
        rec_enum = menu_layout.enum_names(view, "UI_MODE_REC")
    except (ValueError, KeyError, IndexError) as error:
        raise StockInputError("Overlay-opacity X70 source evidence is unavailable: " + str(error)) from error
    if rec_enum.get("UI_MODE_REC") != ABI["rec_mode_value"]:
        _fail("X70 UI_MODE_REC enum differs from the opacity policy")
    comp = _source_compositor(view, selected_rows)
    saved_window = comp["snapshot_fields"]["saved_window"]
    if saved_window["alpha_base"] != 0xa4:
        _fail("source saved stock-window alpha base differs from the compositor proof")
    configure_binding = _configure_selected_range(
        view, hooks["body"], bodies["display_write_selected_range"]["target"]["entry"])
    selected = _selected_range_contract(
        view, bodies["display_write_selected_range"]["target"]["entry"],
        roots["display_configuration_selection"]["address"],
        bodies["display_write_range_packet"]["target"]["entry"])
    primary = _primary_flags_contract(
        view, bodies["display_set_primary_enabled"]["target"]["entry"],
        roots["display_saved_bank"]["address"], comp["display"]["saved"]["stride"])
    cursor = _menu_active_contract(
        view, bodies["menu_cursor_dispatch_event"]["target"]["entry"],
        bodies["ui_menu_get_cursor_field_1368"]["target"]["entry"],
        roots["menu_cursor"]["address"], ABI["menu_cursor_active_offset"])
    mode = _mode_contract(
        view, bodies["ui_initialize_frame_policy_and_categories"]["target"]["entry"],
        bodies["ui_build_display_selection_commands"]["target"]["entry"],
        roots["frame_policy"]["address"], ABI["frame_policy_rec_mode_offset"])
    native_mode = _native_state_mode(entry, roots["frame_policy"]["address"], mode)
    return dict(firmware_id=SOURCE, firmware_sha256=entry["source"]["sha256"],
                proof_kind="checked-source-contract", bindings=roots, bodies=bodies,
                configure_display=dict(locator=hooks["locator"], body=hooks["body"],
                                       selected_range_call=configure_binding),
                compositor=comp, selected_engine=selected["selected_engine"],
                saved_range_alpha_base_offset=saved_window["alpha_base"],
                range_packet=selected["packet"], primary_flags=primary,
                menu_cursor_active=cursor, frame_policy_mode=mode,
                native_state_mode=native_mode,
                rec_enum=dict(name="UI_MODE_REC", value=ABI["rec_mode_value"], cases=rec_enum),
                limits="Static X70 source-byte and selected-facts proof; no target corpus or execution claim.")


def _include(inputs, path):
    path = Path(path)
    # Snapshot dependencies may link to the checkout; retain the logical
    # workspace path in the input receipt before following the link.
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
            raise StockInputError("Overlay-opacity proof input is outside the workspace") from error
    if (ROOT / relative).resolve() != path or not path.is_file():
        _fail("proof input path is unavailable: " + str(relative))
    inputs[str(relative)] = hashlib.sha256(path.read_bytes()).hexdigest()


def _include_firmware(inputs, entry):
    _include(inputs, entry["_dir"] / "firmware.json")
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


def _input_snapshot(firmware_id, target, entry):
    inputs = {}
    for relative in SOURCE_INPUTS:
        _include(inputs, ROOT / relative)
    _include(inputs, ROOT / "decomp/mods/targets" / (firmware_id + ".json"))
    _include(inputs, stock_facts.firmware_file(entry, "facts.json"))
    for key in ("mod_facts", "symbol_map", "layout_map"):
        if target.get(key):
            _include(inputs, stock_facts.target_file(target, key))
    _include_firmware(inputs, entry)
    source_entry = registry.load(SOURCE)
    if firmware_id != SOURCE:
        _include_firmware(inputs, source_entry)
        ledger_map = mod_symbols.ledger_map(entry)
        _include(inputs, ledger_map)
        if stock_facts.selected() is None:
            _include(inputs, ledger_map.with_suffix(".json"))
    dependencies = [
        ROOT / "decomp/tools/mod_port.py",
        ROOT / "decomp/tools/mod_symbols.py", ROOT / "decomp/tools/stock_code.py",
        ROOT / "decomp/mods/lib/resources/stock_choice_inputs.py",
        ROOT / "tools/firmware_registry.py",
        ROOT / "tools/corpus.py",
        ROOT / "tools/bringup/locators/compositor_layout.py",
        ROOT / "tools/bringup/locators/screen_cache_hooks.py",
        ROOT / "tools/bringup/locators/menu_layout.py",
        ROOT / "tools/bringup/locators/instruction_contract.py",
        ROOT / "tools/bringup/locators/corpus.py",
        ROOT / "tools/bringup/locators/firmware_image.py",
        ROOT / "uv.lock",
    ]
    for path in dependencies:
        _include(inputs, path)
    for path in sorted((ROOT / "tools/bringup/locators").glob("*.py")):
        _include(inputs, path)
    return inputs


def _header(proof):
    bindings = proof["bindings"]
    constants = {
        "FIRMWARE_ID": f'"{proof["firmware_id"]}"',
        "FIRMWARE_SHA256": f'"{proof["firmware_sha256"]}"',
        "REC_MODE_VALUE": _hex(ABI["rec_mode_value"]),
        "DISPLAY_CONFIGURATION_SELECTION_BASE": _hex(bindings["display_configuration_selection"]["address"]),
        "DISPLAY_SELECTED_BRIDGE_MODE_OFFSET": _hex(proof["selected_engine"]["bridge_mode_offset"]),
        "DISPLAY_SELECTED_PRIMARY_SOURCE_OFFSET": _hex(proof["selected_engine"]["primary_source_offset"]),
        "DISPLAY_SAVED_BANK_BASE": _hex(bindings["display_saved_bank"]["address"]),
        "DISPLAY_SAVED_CONTEXT_STRIDE": _hex(proof["primary_flags"]["context_stride"]),
        "DISPLAY_SAVED_RANGE_ALPHA_BASE_OFFSET": _hex(proof["saved_range_alpha_base_offset"]),
        "DISPLAY_SAVED_PRIMARY_FLAGS_OFFSET": _hex(proof["primary_flags"]["offset"]),
        "DISPLAY_SAVED_PRIMARY_FLAGS_MASK": _hex(proof["primary_flags"]["mask"]),
        "MENU_CURSOR_BASE": _hex(bindings["menu_cursor"]["address"]),
        "MENU_CURSOR_ACTIVE_OFFSET": _hex(proof["menu_cursor_active"]["offset"]),
        "RANGE_PACKET_SIZE": _hex(proof["range_packet"]["size"]),
        "RANGE_ALPHA_BYTE": _hex(proof["range_packet"]["alpha_byte"]),
    }
    for name, binding in proof["bodies"].items():
        constants["BODY_" + name.upper()] = _hex(binding["target"]["entry"])
    constants["CONFIGURE_SELECTED_RANGE_CALL"] = _hex(
        proof["configure_display"]["selected_range_call"]["site"])
    lines = ["/* Generated by lib/screen/exr2/overlay-opacity/generate.py; do not edit. */",
             "#ifndef OVERLAY_OPACITY_ABI_GENERATED_H",
             "#define OVERLAY_OPACITY_ABI_GENERATED_H"]
    lines.extend(f"#define OVERLAY_OPACITY_ABI_{name} {value}" for name, value in constants.items())
    lines.extend(["", "#endif", ""])
    return "\n".join(lines)


def generate(out, firmware_id):
    if firmware_id not in TARGETS:
        _fail("is unsupported for selected firmware")
    target, _stocks, _rows, _reviewed, entry = _mapped_rows(firmware_id)
    before = _input_snapshot(firmware_id, target, entry)
    proof = _source_proof() if firmware_id == SOURCE else _target_proof(firmware_id)
    proof["inputs"] = None
    after = _input_snapshot(firmware_id, target, entry)
    if before != after:
        _fail("evidence inputs changed while generating")
    proof["inputs"] = after
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    (out / "overlay_opacity_abi.generated.h").write_text(_header(proof))
    (out / "overlay_opacity_abi.generated.json").write_text(
        json.dumps(proof, sort_keys=True, indent=2) + "\n")
    return after


if __name__ == "__main__":
    run_generator(generate)
