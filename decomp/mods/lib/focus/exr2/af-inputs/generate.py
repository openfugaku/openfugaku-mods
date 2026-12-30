#!/usr/bin/env python3
"""Select a checked AF meter bucket adapter from the target declaration."""
import csv
from bisect import bisect_right
import capstone
import hashlib
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[6]
from decomp.tools import stock_symbols
from tools import stock_facts
from tools import firmware_registry as registry
from tools import function_bounds
from decomp.tools import mod
from decomp.tools import stock_code
from decomp.tools import mod_port
from decomp.tools import mod_symbols
from decomp.tools import strict_json
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError


DECLARATION = "af_meter_bucket_adapter"
PROFILE_REMAPPED = "profile-remapped"
NATIVE_NORMALIZED = "native-normalized"
IMPLEMENTATIONS = {
    PROFILE_REMAPPED: "meter_bucket_profile_remapped.inc",
    NATIVE_NORMALIZED: "meter_bucket_native_normalized.inc",
}

# A profile-remapped firmware whose map has no per-row code hashes checks its
# gate, selector, descriptor and remapper against complete-body hashes here.
PROFILE_FUNCTIONS = "af-meter-bucket-functions.json"
PROFILE_FUNCTION_NAMES = ("peak_gate_position_valid", "select_work_scale",
                          "profile_get_descriptor_word0", "operation_remap_mode_index")


def profile_functions_path(firmware_id):
    return stock_facts.ledger_file(firmware_id, PROFILE_FUNCTIONS)


def _profile_function_hashes(firmware_id):
    path = profile_functions_path(firmware_id)
    if not path.is_file():
        raise StockInputError(f"{firmware_id}: no checked profile-remapped AF function bodies")
    facts = strict_json.load(path)
    hashes = facts.get("function_sha256") if isinstance(facts, dict) else None
    if (not isinstance(hashes, dict) or facts.get("schema") != 1 or facts.get("firmware_id") != firmware_id
            or tuple(hashes) != PROFILE_FUNCTION_NAMES):
        raise StockInputError(f"{path.relative_to(ROOT)} is not this firmware's schema 1 facts")
    return hashes


def _target_address(row):
    try:
        return int(row["other_address"], 0)
    except (KeyError, TypeError, ValueError) as error:
        raise StockInputError("AF meter bucket contract has an unlocated function") from error


def _ranges(row):
    try:
        result = json.loads(row["other_ranges"])
    except (KeyError, TypeError, json.JSONDecodeError) as error:
        raise StockInputError("AF meter bucket contract requires complete function ranges") from error
    if (row.get("kind") != "function" or not result or
            any(type(pair) is not list or len(pair) != 2 or
                type(pair[0]) is not int or type(pair[1]) is not int or
                pair[0] % 4 or pair[1] <= pair[0] or (pair[1] - pair[0]) % 4
                for pair in result)):
        raise StockInputError("AF meter bucket contract has malformed function ranges")
    return result


def _body_hash(row, read):
    return stock_code.range_hash(read, _ranges(row))


def _checked_row(rows, name, read, expected=None):
    row = rows.get(name)
    if row is None:
        raise StockInputError("AF meter bucket contract lacks checked function: " + name)
    observed = _body_hash(row, read)
    pinned = row.get("other_sha256") or expected
    if not pinned or observed != pinned:
        raise StockInputError("AF meter bucket contract code changed: " + name)
    return row, observed


def _instructions(row, read):
    decoded = []
    for start, end in _ranges(row):
        for address in range(start, end, 4):
            instruction = stock_code.instruction(read, address)
            decoded.append((address, instruction.mnemonic, instruction.op_str))
    return decoded


def _has_ordered(instructions, expected):
    cursor = 0
    for _, mnemonic, operands in instructions:
        if (mnemonic, operands) == expected[cursor]:
            cursor += 1
            if cursor == len(expected):
                return True
    return False


def _read_analysis(target, entry):
    units = target.get("stock_units", ["main"])
    calls, functions = [], {}
    for unit in units:
        from tools import function_bounds

        try:
            rows = function_bounds.read(entry, unit)
        except FileNotFoundError as error:
            raise StockInputError(f"{entry['id']}: complete target caller analysis unavailable") from error
        spans = []
        for row in rows:
            ranges = []
            for span in row.body_ranges.split(","):
                start, inclusive_end = span.split("-")
                ranges.append((int(start, 16), int(inclusive_end, 16) + 1))
            functions[(unit, row.entry)] = ranges
            spans.extend((lo, hi, row.entry) for lo, hi in ranges)
        spans.sort()
        starts = [span[0] for span in spans]
        regions = registry.regions(entry, unit)
        if unit != "main":
            regions += registry.regions(entry)
        for base, data in regions:
            for offset in range(0, len(data) // 4 * 4, 4):
                word = int.from_bytes(data[offset:offset + 4], "little")
                if word >> 24 != 0xeb:
                    continue
                address = base + offset
                index = bisect_right(starts, address) - 1
                if index < 0 or not (spans[index][0] <= address < spans[index][1]):
                    continue
                displacement = ((word & 0xffffff) ^ 0x800000) - 0x800000
                calls.append((unit, dict(caller=f"{spans[index][2]:08x}",
                                         callsite=f"{address:08x}",
                                         target=f"{address + 8 + displacement * 4:08x}",
                                         type="UNCONDITIONAL_CALL")))
    # A frozen corpus keeps the labels of its export; ledger function names
    # take precedence, as they do when the corpus is exported again.
    ledger = stock_facts.registered_ledger_file(entry, "symbols.tsv")
    inputs = {}
    if ledger.is_file():
        relative, logical = _logical_input(ledger)
        inputs[str(relative)] = hashlib.sha256(logical.read_bytes()).hexdigest()
        with ledger.open(newline="") as stream:
            names = {int(row["address"], 16): row["name"]
                     for row in csv.DictReader(stream, delimiter="\t") if row["kind"] == "function"}
        # Committed function peers name call targets the ledger omits, from
        # their reviewed X70 counterpart.
        from tools import function_peers
        reference = {}
        for name, address in mod_symbols.build.read_symbols("app").items():
            reference.setdefault(address, name)
        try:
            peers = function_peers.read(entry)
        except (KeyError, FileNotFoundError, OSError):
            peers = ()
        peer_names = {}
        for peer in peers:
            name = reference.get(peer.reference_entry)
            if name is not None:
                peer_names.setdefault((peer.other_unit, peer.other_entry), name)
        peers_path = function_peers.slice_path(entry)
        if peer_names and peers_path.is_file():
            relative, logical = _logical_input(peers_path)
            inputs[str(relative)] = hashlib.sha256(logical.read_bytes()).hexdigest()
        for unit, edge in calls:
            if edge.get("target"):
                target = int(edge["target"], 16)
                edge["target_symbol"] = (names.get(target)
                                          or peer_names.get((unit, target))
                                          or edge.get("target_symbol"))
    return calls, functions, inputs


def _edge_contract(calls, functions, read, caller, callee):
    caller, callee = int(caller), int(callee)
    matches = []
    for unit, edge in calls:
        if not edge.get("caller") or not edge.get("callsite") or not edge.get("target"):
            continue
        try:
            source = int(edge["caller"], 16)
            site = int(edge["callsite"], 16)
            destination = int(edge["target"], 16)
        except (KeyError, TypeError, ValueError) as error:
            raise StockInputError("AF meter bucket caller graph is malformed") from error
        if source != caller or destination != callee:
            continue
        if edge.get("type") != "UNCONDITIONAL_CALL":
            raise StockInputError("AF meter bucket caller is not a direct call")
        ranges = functions.get((unit, source))
        if not ranges or not any(start <= site and site + 4 <= end for start, end in ranges):
            raise StockInputError("AF meter bucket call is outside a complete caller body")
        branch = mod.decode_branch(int.from_bytes(read(site, 4), "little"), site)
        if not branch or not branch["link"] or branch["target"] != callee:
            raise StockInputError("AF meter bucket caller bytes disagree with the checked call graph")
        matches.append((unit, source, site, ranges))
    return matches


def _incoming_edges(calls, functions, read, callee):
    callee = int(callee)
    matches = []
    for unit, edge in calls:
        if not edge.get("caller") or not edge.get("callsite") or not edge.get("target"):
            continue
        try:
            caller = int(edge["caller"], 16)
            site = int(edge["callsite"], 16)
            destination = int(edge["target"], 16)
        except (KeyError, TypeError, ValueError) as error:
            raise StockInputError("AF meter bucket caller graph is malformed") from error
        if destination != callee:
            continue
        if edge.get("type") != "UNCONDITIONAL_CALL":
            raise StockInputError("AF meter bucket caller is not a direct call")
        ranges = functions.get((unit, caller))
        if not ranges or not any(start <= site and site + 4 <= end for start, end in ranges):
            raise StockInputError("AF meter bucket call is outside a complete caller body")
        branch = mod.decode_branch(int.from_bytes(read(site, 4), "little"), site)
        if not branch or not branch["link"] or branch["target"] != callee:
            raise StockInputError("AF meter bucket caller bytes disagree with the checked call graph")
        matches.append((unit, caller, site, ranges))
    return matches


def _body_instructions(ranges, read):
    result = []
    for start, end in ranges:
        for address in range(start, end, 4):
            instruction = stock_code.instruction(read, address)
            result.append((address, instruction.mnemonic, instruction.op_str))
    return result


def _stack_word_store(instructions, read, callsite):
    index = next((i for i, item in enumerate(instructions) if item[0] == callsite), None)
    if index is None:
        return None
    for i in range(index - 1, -1, -1):
        address, mnemonic, operands = instructions[i]
        decoded, writes = _instruction_access(read, address)
        if (_is_call(decoded) or _is_control_transfer(decoded, writes)):
            break
        if mnemonic != "str":
            continue
        match = re.fullmatch(r"(r\d+), \[sp, #(0x[0-9a-f]+|\d+)\]", operands)
        if match and int(match.group(2), 0) == 4:
            if _straight_line(instructions, read, i, index):
                return i, match.group(1)
            return None
    return None


def _instruction_access(read, address):
    # Detailed decoding is local to this proof; other map consumers retain
    # their ordinary lightweight decoder.
    decoder = getattr(_instruction_access, "decoder", None)
    if decoder is None:
        decoder = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
        decoder.detail = True
        _instruction_access.decoder = decoder
    instructions = list(decoder.disasm(read(address, 4), address))
    if len(instructions) != 1 or instructions[0].size != 4:
        raise StockInputError("AF meter bucket instruction is not one A32 word")
    instruction = instructions[0]
    try:
        _, write_ids = instruction.regs_access()
    except capstone.CsError as error:
        raise StockInputError("AF meter bucket instruction access is unavailable") from error
    writes = {_canonical_register(decoder.reg_name(register)) for register in write_ids}
    return instruction, writes


def _canonical_register(register):
    return {"sb": "r9", "sl": "r10", "fp": "r11", "ip": "r12",
            "sp": "r13", "lr": "r14", "pc": "r15"}.get(register.lower(), register.lower())


def _is_call(instruction):
    return instruction.group(capstone.CS_GRP_CALL)


def _is_control_transfer(instruction, writes):
    return (instruction.group(capstone.CS_GRP_JUMP) or
            instruction.group(capstone.CS_GRP_RET) or
            "r15" in writes)


def _writes_register(read, instruction, register):
    _, writes = _instruction_access(read, instruction[0])
    return _canonical_register(register) in writes


def _straight_line(instructions, read, start, end, *, register=None):
    """Prove a local value lifetime has no writes or alternate branch entry."""
    if end < start:
        return False
    for index in range(start, end):
        address = instructions[index][0]
        if instructions[index + 1][0] != address + 4:
            return False
        decoded, writes = _instruction_access(read, address)
        branch = mod.decode_branch(int.from_bytes(read(address, 4), "little"), address)
        call = _is_call(decoded)
        if call:
            if not branch or not branch["link"]:
                return False
            if register is not None and _canonical_register(register) not in {
                    f"r{number}" for number in range(4, 12)}:
                return False
        elif _is_control_transfer(decoded, writes):
            return False
        if register is not None and index > start and _canonical_register(register) in writes:
            return False

    first_address = instructions[start][0]
    after_end = instructions[end][0] + 4
    for address, _, _ in instructions:
        branch = mod.decode_branch(int.from_bytes(read(address, 4), "little"), address)
        if branch and first_address <= branch["target"] < after_end:
            return False
    return True


def _frame_local_pointer(instructions, read, before, register):
    for i in range(before - 1, max(-1, before - 5), -1):
        _, mnemonic, operands = instructions[i]
        match = re.fullmatch(r"(r\d+), fp, #(0x[0-9a-f]+|\d+)", operands)
        if _writes_register(read, instructions[i], register):
            if (mnemonic == "sub" and match and match.group(1) == register and
                    _straight_line(instructions, read, i, before, register=register)):
                return -int(match.group(2), 0)
            return None
    return None


def _frame_local_load(instructions, read, before, register):
    for i in range(before - 1, max(-1, before - 5), -1):
        _, mnemonic, operands = instructions[i]
        match = re.fullmatch(r"(r\d+), \[fp, #(-0x[0-9a-f]+|-\d+)\]", operands)
        if _writes_register(read, instructions[i], register):
            if (mnemonic == "ldr" and match and match.group(1) == register and
                    _straight_line(instructions, read, i, before, register=register)):
                return i, int(match.group(2), 0)
            return None
    return None


def _frame_local_store(instruction):
    _, mnemonic, operands = instruction
    if mnemonic not in ("str", "strb", "strh"):
        return None
    match = re.fullmatch(r"r\d+, \[fp, #(-0x[0-9a-f]+|-\d+)\]", operands)
    return int(match.group(1), 0) if match else None


def _bucket_dataflow(ranges, read, selector_site, gate_site):
    """Require selector's output pointer local to be loaded into gate arg 6."""
    instructions = _body_instructions(ranges, read)
    selector_store = _stack_word_store(instructions, read, selector_site)
    gate_store = _stack_word_store(instructions, read, gate_site)
    if selector_store is None or gate_store is None:
        return None
    selector_index, selector_register = selector_store
    gate_index, gate_register = gate_store
    bucket_local = _frame_local_pointer(instructions, read, selector_index, selector_register)
    loaded = _frame_local_load(instructions, read, gate_index, gate_register)
    if bucket_local is None or loaded is None or loaded[1] != bucket_local:
        return None
    load_index = loaded[0]
    selector_call_index = next((i for i, item in enumerate(instructions)
                                if item[0] == selector_site), None)
    if (selector_call_index is None or
            not _straight_line(instructions, read, selector_call_index, load_index)):
        return None
    if any(_frame_local_store(instruction) == bucket_local
           for instruction in instructions
           if selector_site < instruction[0] < instructions[load_index][0]):
        return None
    return dict(output_local=f"fp-{abs(bucket_local):#x}",
                gate_value_load=f"{instructions[load_index][0]:#010x}")


def _common_selector_gate_call(calls, functions, read, selector, gate, *, require_bucket_flow=False):
    selector_edges = _incoming_edges(calls, functions, read, selector)
    gate_edges = _incoming_edges(calls, functions, read, gate)
    candidates = []
    for unit, caller, selection_site, ranges in selector_edges:
        for gate_unit, gate_caller, gate_site, _ in gate_edges:
            if unit == gate_unit and caller == gate_caller and selection_site < gate_site:
                flow = _bucket_dataflow(ranges, read, selection_site, gate_site) if require_bucket_flow else None
                if not require_bucket_flow or flow is not None:
                    candidates.append((unit, caller, selection_site, gate_site, ranges, flow))
    if not candidates:
        raise StockInputError("AF meter bucket selector and gate lack an ordered common caller")
    unit, caller, selection_site, gate_site, ranges, flow = min(candidates)
    result = dict(unit=unit, caller=f"{caller:#010x}", selector_call=f"{selection_site:#010x}",
                gate_call=f"{gate_site:#010x}",
                caller_sha256=stock_code.range_hash(read, ranges))
    if flow:
        result["bucket_dataflow"] = flow
    return result


def _caller_edges_named(calls, functions, read, caller, symbol):
    caller = int(caller)
    matches = []
    for unit, edge in calls:
        if not edge.get("caller") or not edge.get("callsite") or not edge.get("target"):
            continue
        if int(edge["caller"], 16) != caller or edge.get("target_symbol") != symbol:
            continue
        site = int(edge["callsite"], 16)
        target = int(edge["target"], 16)
        ranges = functions.get((unit, caller))
        if edge.get("type") != "UNCONDITIONAL_CALL" or not ranges or not any(
                start <= site and site + 4 <= end for start, end in ranges):
            raise StockInputError("AF meter bucket helper call is outside its complete body")
        branch = mod.decode_branch(int.from_bytes(read(site, 4), "little"), site)
        if not branch or not branch["link"] or branch["target"] != target:
            raise StockInputError("AF meter bucket helper call bytes disagree with corpus")
        matches.append(site)
    return matches


def _verify_profile_remapped(firmware_id, rows, read, calls, functions):
    checked = {}
    for name, expected_hash in _profile_function_hashes(firmware_id).items():
        row, observed = _checked_row(rows, name, read, expected_hash)
        checked[name] = dict(address=f"{_target_address(row):#010x}", sha256=observed)
    gate = rows["peak_gate_position_valid"]
    remap = rows["operation_remap_mode_index"]
    edges = _edge_contract(calls, functions, read, _target_address(gate), _target_address(remap))
    if not edges:
        raise StockInputError("Profile-remapped AF bucket contract lacks a gate-to-remapper call")
    remap_instructions = _instructions(remap, read)
    if not _has_ordered(remap_instructions, [("cmp", "r0, #0x7a"), ("movw", "r3, #0x10d")]):
        raise StockInputError("Profile-remapped AF bucket contract changed its stock mode cases")
    selector = rows["select_work_scale"]
    caller = _common_selector_gate_call(calls, functions, read,
                                        _target_address(selector), _target_address(gate),
                                        require_bucket_flow=True)
    return dict(implementation=PROFILE_REMAPPED, functions=checked,
                gate_remapper_calls=[f"{edge[2]:#010x}" for edge in edges], caller=caller)


def _gate_bucket_base(instructions):
    """Two-part address the gate adds after normalizing, or None.

    The first add is the generation's normalization base and the second is the
    mode-bucket offset inside it. Both change with the firmware generation
    (0xe100/0x66 on the X-E2 family, 0xe000/0x13 on the X100S family), so the
    proof records the pair instead of pinning one generation's values.
    """
    cursor = 0
    for mnemonic, operands in (("ldr", "r5, [fp, #8]"), ("cmp", "r5, #2"),
                               ("subhi", "r5, r5, #1")):
        while cursor < len(instructions) and (instructions[cursor][1], instructions[cursor][2]) != (mnemonic, operands):
            cursor += 1
        if cursor == len(instructions):
            return None
        cursor += 1
    for index in range(cursor, len(instructions) - 1):
        _, mnemonic, operands = instructions[index]
        next_mnemonic, next_operands = instructions[index + 1][1:]
        match = re.fullmatch(r"r0, r5, #(0x[0-9a-f]+|\d+)", operands)
        tail = re.fullmatch(r"r0, r0, #(0x[0-9a-f]+|\d+)", next_operands)
        if mnemonic == "add" and match and next_mnemonic == "add" and tail:
            return int(match.group(1), 0), int(tail.group(1), 0)
    return None


def _selector_bucket_read(instructions):
    """Registers carrying the selector's bucket word: (base, read-back), or None.

    The selector stores the immediate 2 through a pointer and reads the bucket
    word back after the scale lookup. Which registers hold the pointer and the
    read-back value is the compiler's choice and differs by generation (r4 and
    r0 on the X-E2 family, r5 and r3 on the X100S family).
    """
    for index, (_, mnemonic, operands) in enumerate(instructions):
        store = re.fullmatch(r"(r\d+), #2", operands)
        if mnemonic != "mov" or not store:
            continue
        value = store.group(1)
        for later in range(index + 1, len(instructions)):
            written = re.fullmatch(rf"{value}, \[(r\d+)\]", instructions[later][2])
            if instructions[later][1] != "str" or not written:
                continue
            base = written.group(1)
            for third in range(later + 1, len(instructions)):
                read = re.fullmatch(rf"(r\d+), \[{base}\]", instructions[third][2])
                if instructions[third][1] == "ldr" and read:
                    return base, read.group(1)
            return None
    return None


def _inlined_scale_lookup(instructions, base):
    """The selector's inlined scale-table read of its bucket word, or None.

    Bodies built without a separate operation_lookup_result_scale (X100S,
    X100T, X20, X30, XQ1, XQ2) read the table inside the selector: the table
    base by MOVW/MOVT, the bucket word back through `base`, the index doubled
    and one halfword loaded from the table at that index, as five consecutive
    instructions.
    """
    for index in range(len(instructions) - 4):
        (address, low_op, low), (_, high_op, high), (_, load_op, load), \
            (_, shift_op, shift), (_, entry_op, entry) = instructions[index:index + 5]
        low_match = re.fullmatch(r"(r\d+), #(0x[0-9a-f]+|\d+)", low)
        if low_op != "movw" or not low_match:
            continue
        table = low_match.group(1)
        high_match = re.fullmatch(rf"{table}, #(0x[0-9a-f]+|\d+)", high)
        load_match = re.fullmatch(rf"(r\d+), \[{base}\]", load)
        if high_op != "movt" or not high_match or load_op != "ldr" or not load_match:
            continue
        bucket = load_match.group(1)
        if (shift_op, shift) != ("lsl", f"{bucket}, {bucket}, #1"):
            continue
        if entry_op != "ldrh" or not re.fullmatch(rf"r\d+, \[{table}, {bucket}\]", entry):
            continue
        return dict(form="inlined", address=f"{address:#010x}",
                    table=f"{int(high_match.group(1), 0) << 16 | int(low_match.group(2), 0):#010x}")
    return None


def _verify_native_normalized(rows, read, calls, functions):
    gate, gate_hash = _checked_row(rows, "peak_gate_position_valid", read)
    selector, selector_hash = _checked_row(rows, "select_work_scale", read)
    gate_instructions = _instructions(gate, read)
    bucket_base = _gate_bucket_base(gate_instructions)
    if bucket_base is None:
        raise StockInputError("Native AF gate no longer consumes a normalized bucket")
    selector_instructions = _instructions(selector, read)
    bucket_registers = _selector_bucket_read(selector_instructions)
    if bucket_registers is None:
        raise StockInputError("Native AF selector no longer emits its bucket through the checked output")
    lookup_calls = _caller_edges_named(calls, functions, read, _target_address(selector),
                                       "operation_lookup_result_scale")
    if lookup_calls:
        scale_lookup = dict(form="call", callsites=[f"{site:#010x}" for site in lookup_calls])
    else:
        scale_lookup = _inlined_scale_lookup(selector_instructions, bucket_registers[0])
    if scale_lookup is None:
        raise StockInputError("Native AF selector lacks its scale lookup caller or inlined table read")
    caller = _common_selector_gate_call(calls, functions, read,
                                        _target_address(selector), _target_address(gate),
                                        require_bucket_flow=True)
    return dict(implementation=NATIVE_NORMALIZED,
                gate_bucket_base=[f"{value:#x}" for value in bucket_base],
                selector_bucket_base=bucket_registers[0],
                selector_bucket_register=bucket_registers[1],
                functions={"peak_gate_position_valid": dict(address=f"{_target_address(gate):#010x}",
                                                             sha256=gate_hash),
                           "select_work_scale": dict(address=f"{_target_address(selector):#010x}",
                                                     sha256=selector_hash)},
                scale_lookup=scale_lookup,
                caller=caller)


def verify_contract(target, rows, read, calls, functions):
    """Prove the declared adapter matches complete native bodies and callers."""
    implementation = target.get(DECLARATION)
    if implementation not in IMPLEMENTATIONS:
        raise StockInputError("AF meter bucket adapter declaration is missing or unsupported")
    if implementation == PROFILE_REMAPPED:
        return _verify_profile_remapped(target.get("firmware"), rows, read, calls, functions)
    return _verify_native_normalized(rows, read, calls, functions)


def _include(inputs, path):
    relative, logical = _logical_input(path)
    inputs[str(relative)] = hashlib.sha256(logical.read_bytes()).hexdigest()


def _logical_input(path):
    path = Path(path).absolute()
    if path.is_relative_to(ROOT):
        relative = path.relative_to(ROOT)
    else:
        resolved = path.resolve()
        relative = Path(".tools") / resolved.relative_to((ROOT / ".tools").resolve())
    logical = ROOT / relative
    if logical.resolve() != path.resolve():
        raise ValueError("AF meter bucket input differs from its workspace path")
    return relative, logical


def _target_inputs(target, entry):
    inputs = {}
    target_path = ROOT / "decomp/mods/targets" / f"{target['name']}.json"
    _include(inputs, target_path)
    if target.get("mod_facts"):
        _include(inputs, stock_facts.target_file(target, "mod_facts"))
    _include(inputs, entry["_dir"] / "firmware.json")
    if target.get("symbol_map"):
        _include(inputs, stock_facts.target_file(target, "symbol_map"))
    for unit in target.get("stock_units", ["main"]):
        manifest = registry.mapped_manifest(entry, unit=unit)
        manifest_path = registry.unit_path(entry, "mapped", unit) / "manifest.json"
        _include(inputs, manifest_path)
        _include(inputs, function_bounds.slice_path(entry))
        for section in manifest["sections"]:
            _include(inputs, ROOT / section["file"])
    if entry["id"] == "x70-110":
        _include(inputs, ROOT / "decomp/tools/build.py")
        for path in stock_symbols.input_files(entry):
            _include(inputs, path)
    return inputs


def generate(out, firmware_id):
    out = Path(out)
    if not (mod.MODS / 'targets' / f'{firmware_id}.json').is_file():
        raise StockInputError(f'{firmware_id}: no checked AF meter bucket target')
    target, stocks, rows, _ = mod_port.load_target(firmware_id)
    if target.get("firmware") != firmware_id:
        raise StockInputError("AF meter bucket target identity differs from selected firmware")
    entry = registry.load(firmware_id)
    if entry["source"]["sha256"] != target.get("firmware_sha256"):
        raise StockInputError("AF meter bucket target firmware hash changed")
    read = stock_code.reader([(item["base"], item["data"]) for item in stocks])
    calls, functions, analysis_inputs = _read_analysis(target, entry)
    proof = verify_contract(target, rows, read, calls, functions)
    implementation = IMPLEMENTATIONS[proof["implementation"]]

    out.mkdir(parents=True, exist_ok=True)
    (out / "af_meter_bucket_adapter.generated.c").write_text(
        "/* Generated from the target's checked AF bucket contract. */\n"
        f'#include "../{implementation}"\n')
    (out / "af_meter_bucket_contract.generated.json").write_text(json.dumps(
        dict(firmware=firmware_id, **proof), sort_keys=True, indent=2) + "\n")

    inputs = _target_inputs(target, entry)
    inputs.update(analysis_inputs)
    if proof["implementation"] == PROFILE_REMAPPED:
        _include(inputs, profile_functions_path(firmware_id))
    for path in (ROOT / "decomp/mods/lib/focus/exr2/af-inputs/assets.json",
                 ROOT / "decomp/mods/lib/focus/exr2/af-inputs/generate.py",
                 ROOT / "decomp/mods/lib/focus/exr2/af-inputs/meter_bucket_profile_remapped.inc",
                 ROOT / "decomp/mods/lib/focus/exr2/af-inputs/meter_bucket_native_normalized.inc",
                 ROOT / "decomp/tools/mod.py", ROOT / "decomp/tools/mod_port.py",
                 ROOT / "decomp/tools/mod_symbols.py", ROOT / "decomp/tools/stock_code.py", ROOT / "tools/firmware_registry.py"):
        _include(inputs, path)
    _include(inputs, ROOT / "decomp/mods/lib/resources/stock_choice_inputs.py")
    return inputs


if __name__ == "__main__":
    from decomp.mods.lib.resources.stock_choice_inputs import run_generator
    run_generator(generate)
