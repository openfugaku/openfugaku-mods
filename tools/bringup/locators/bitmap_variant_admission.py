"""Locate the bounded bitmap-variant compare and its stock continuation.

The reference routine is resolved by its X70 function-family name. A target
candidate is accepted only when its checked function body has the same code
role: add the bitmap ID base, load a 16-bit bound, compare r2/r3, branch with
BLS to the success return, and retain the stock sentinel fallback. The target
is searched across complete, byte-verified corpus units; no camera address or
unit name is assumed.
"""
import csv
import hashlib
import json
import struct

from .corpus import Corpus
from tools import firmware_registry as registry


SOURCE_FIRMWARE = 'x70-110'
SOURCE_FUNCTION = 'ov48b_any_resource_variants'
MAX_FUNCTION_SIZE = 0x10000


def _register(instruction, index):
    if len(instruction.operands) <= index or instruction.operands[index].type != 1:
        return None
    return instruction.reg_name(instruction.operands[index].reg)


def _immediate(instruction, index):
    if len(instruction.operands) <= index or instruction.operands[index].type != 2:
        return None
    operand = instruction.operands[index]
    if operand.shift.value:
        return None
    return operand.imm


def _body_ranges(view, entry):
    # Some complete Ghidra bodies have a secondary block below their entry.
    # Keep the full indexed body instead of requiring its first span to equal
    # the entry, while still requiring the entry itself to belong to a span.
    view.function_at(entry)
    ranges = tuple((lo, hi) for lo, hi, start in view._function_ranges if start == entry)
    if (not ranges or not any(lo <= entry < hi for lo, hi in ranges)
            or any(lo % 4 or hi % 4 or hi <= lo for lo, hi in ranges)
            or any(left[1] > right[0] for left, right in zip(ranges, ranges[1:]))):
        raise ValueError('Bitmap-admission function lacks complete ordered ARM ranges')
    return ranges


def _code(view, entry):
    ranges = _body_ranges(view, entry)
    size = sum(hi - lo for lo, hi in ranges)
    if size > MAX_FUNCTION_SIZE:
        raise ValueError('Bitmap-admission function exceeds the checked size bound')
    instructions = []
    raw = bytearray()
    for lo, hi in ranges:
        body = view.read(lo, hi - lo)
        decoded = view.instructions(lo, hi - lo)
        if (len(decoded) * 4 != len(body)
                or any(ins.address != lo + n * 4 for n, ins in enumerate(decoded))):
            raise ValueError('Bitmap-admission function contains undecoded stock bytes')
        instructions.extend(decoded)
        raw.extend(body)
    return instructions, ranges, dict(
        address=entry, unit=view.unit, ranges=[list(span) for span in ranges],
        size=size, sha256=hashlib.sha256(raw).hexdigest())


def _span_contains(ranges, address, size=4):
    return any(lo <= address and address + size <= hi for lo, hi in ranges)


def _instruction_at(by_address, address):
    instruction = by_address.get(address)
    if instruction is None:
        raise ValueError('Bitmap-admission continuation is outside its bounded function')
    return instruction


def _is_pop_return(instruction):
    return instruction.mnemonic == 'pop' and instruction.op_str == '{fp, pc}'


def _candidates(instructions, ranges):
    """Recognize full compare/branch/fallthrough roles in a bounded body."""
    by_address = {ins.address: ins for ins in instructions}
    hits = []
    for compare in instructions:
        if (compare.mnemonic != 'cmp' or _register(compare, 0) != 'r2'
                or _register(compare, 1) != 'r3'):
            continue
        branch = by_address.get(compare.address + 4)
        bound = by_address.get(compare.address - 4)
        add_base = by_address.get(compare.address - 8)
        if (branch is None or branch.mnemonic != 'bls'
                or bound is None or bound.mnemonic != 'movw'
                or _register(bound, 0) != 'r3'
                or _immediate(bound, 1) is None
                or add_base is None or add_base.mnemonic != 'add'
                or add_base.op_str != 'r2, r0, #0x1000000'):
            continue
        target = _immediate(branch, 0)
        if target is None or not _span_contains(ranges, target, 8):
            continue
        success, success_return = (_instruction_at(by_address, target + n * 4)
                                   for n in range(2))
        if success.mnemonic != 'mov' or success.op_str != 'r0, #1' or not _is_pop_return(success_return):
            continue
        fallback = [_instruction_at(by_address, branch.address + 4 + n * 4)
                    for n in range(4)]
        expected = (
            ('cmp', 'r0, #0xfe000000'),
            ('moveq', 'r0, #1'),
            ('movne', 'r0, #0xff'),
        )
        if (any((ins.mnemonic, ins.op_str) != wanted
                for ins, wanted in zip(fallback, expected))
                or not _is_pop_return(fallback[3])):
            continue
        if not (_span_contains(ranges, compare.address, 8)
                and _span_contains(ranges, add_base.address, 4)
                and _span_contains(ranges, target, 8)
                and _span_contains(ranges, branch.address + 4, 16)):
            continue
        site_bytes = compare.bytes + branch.bytes
        hits.append(dict(
            compare=compare.address,
            compare_word=int.from_bytes(compare.bytes, 'little'),
            branch=branch.address,
            branch_word=int.from_bytes(branch.bytes, 'little'),
            branch_condition=branch.mnemonic,
            branch_target=target,
            # The hook replays CMP then resumes at BLS so it consumes CMP flags.
            continuation=branch.address,
            compare_registers=['r2', 'r3'],
            bitmap_id_base=0x1000000,
            bound=_immediate(bound, 1),
            site_sha256=hashlib.sha256(site_bytes).hexdigest(),
            site_size=len(site_bytes),
        ))
    return hits


def _candidate(instructions, ranges):
    """Require exactly one full compare/branch/fallthrough role in a body."""
    hits = _candidates(instructions, ranges)
    if len(hits) != 1:
        raise ValueError(f'Expected one bitmap variant admission compare/continuation, found {len(hits)}')
    return hits[0]


def _complete_unit(view):
    """Require the full function table and its stock-byte validation receipt."""
    path = registry.unit_path(view.entry, 'corpus', view.unit)
    export_path = path / 'export.json'
    functions_path = path / 'functions.tsv'
    try:
        receipt = json.loads(export_path.read_text())
        functions_hash = hashlib.sha256(functions_path.read_bytes()).hexdigest()
    except (OSError, ValueError) as error:
        raise ValueError(f'{view.unit}: missing complete function corpus') from error
    lookup_hash = receipt.get('lookup_index', {}).get('source_sha256', {}).get('functions.tsv')
    if (receipt.get('status') != 'complete'
            or receipt.get('function_limit', 0) != 0
            or receipt.get('firmware_sha256') != view.entry['source']['sha256']
            or receipt.get('firmware_id', view.entry['id']) != view.entry['id']
            or receipt.get('unit', 'main') != view.unit
            or receipt.get('assembly_validation', {}).get('result') != 'ok'
            or lookup_hash != functions_hash):
        raise ValueError(f'{view.unit}: function corpus is incomplete or stale')
    entries = []
    with functions_path.open(newline='') as stream:
        for row in csv.DictReader(stream, delimiter='\t'):
            entries.append(int(row['entry'], 16))
    if not entries or len(entries) != len(set(entries)):
        raise ValueError(f'{view.unit}: function entries are empty or duplicated')
    return tuple(sorted(entries))


def _named_source(source):
    rows = source.families.find(SOURCE_FUNCTION, firmware=source.entry['id'])
    if len(rows) != 1:
        raise ValueError('X70 bitmap-variant source function is not uniquely indexed')
    row = rows[0]
    view = source.in_unit(row['key'].get('unit', 'main'))
    _complete_unit(view)
    code, ranges, pin = _code(view, row['key']['address'])
    site = _candidate(code, ranges)
    return row, view, site, pin


def _candidate_function_entries(view):
    """Use the checked CMP encoding to bound decoding to possible functions."""
    marker = struct.pack('<I', 0xe1520003)  # ARM CMP r2, r3
    pairs = set()
    for base, data in view.regions:
        position = data.find(marker)
        while position >= 0:
            for alias in view.aliases:
                address = base + position + alias
                try:
                    entry, _ = view.function_at(address)
                except ValueError:
                    continue
                pairs.add((entry, address))
            position = data.find(marker, position + 4)
    return tuple(sorted(pairs))


def _callsite_record(instruction, target):
    """Require the decoded instruction and its bytes to prove one A32 BL."""
    if instruction.mnemonic != 'bl' or len(instruction.bytes) != 4:
        raise ValueError('Direct bitmap-variant caller evidence changed from an A32 BL')
    word = int.from_bytes(instruction.bytes, 'little')
    if word >> 24 != 0xeb:
        raise ValueError('Direct bitmap-variant caller bytes are not an unconditional A32 BL')
    displacement = ((word & 0xffffff) ^ 0x800000) - 0x800000
    encoded_target = instruction.address + 8 + displacement * 4
    decoded_target = _immediate(instruction, 0)
    if decoded_target != encoded_target or encoded_target != target:
        raise ValueError(
            f'Direct bitmap-variant caller at {instruction.address:#x} targets '
            f'{encoded_target:#x}, expected {target:#x}')
    return dict(
        address=instruction.address,
        bytes=instruction.bytes.hex(),
        word=word,
        target=encoded_target,
    )


def _unit_code_ranges(entry, unit):
    """Return this unit's executable spans without including main's ranges."""
    manifest = registry.mapped_manifest(entry, unit=unit)
    return tuple((section['address'], section['address'] + section['size'])
                 for section in manifest['sections'] if section.get('executable', True))


def _direct_callers(corpus, target, target_unit, *, view=None):
    """Pin direct callers from the candidate's own complete corpus unit."""
    callers = {}
    view = view or corpus.in_unit(target_unit)
    if view.unit != target_unit:
        raise ValueError('Bitmap-variant caller scan must use the candidate function unit')
    _complete_unit(view)
    code_ranges = _unit_code_ranges(corpus.entry, target_unit)
    function_cache = {}
    for callsite in sorted(set(view.direct_call_sites(target))):
        if not any(lo <= callsite and callsite + 4 <= hi for lo, hi in code_ranges):
            # A non-main FirmwareImage also exposes main's sections. Only
            # attribute callsites to the candidate's own unit.
            continue
        try:
            caller_entry, _ = view.function_at(callsite)
        except ValueError:
            # Raw executable bytes outside indexed function bodies are not
            # caller evidence.
            continue
        if caller_entry not in function_cache:
            code, ranges, pin = _code(view, caller_entry)
            function_cache[caller_entry] = (
                {instruction.address: instruction for instruction in code},
                ranges,
                pin,
            )
        instructions, ranges, pin = function_cache[caller_entry]
        if not _span_contains(ranges, callsite):
            raise ValueError('Bitmap-variant callsite is outside its checked caller body')
        instruction = instructions.get(callsite)
        if instruction is None:
            raise ValueError('Bitmap-variant direct callsite is absent from its checked caller body')
        call = _callsite_record(instruction, target)
        key = target_unit, caller_entry
        record = callers.setdefault(key, dict(function=pin, call_sites=[]))
        record['call_sites'].append(call)
    result = []
    for key in sorted(callers):
        record = callers[key]
        record['call_sites'].sort(key=lambda call: call['address'])
        result.append(record)
    return result


def _local_candidate(view, entry, compare_address):
    """Cheaply reject CMP lookalikes before hashing a complete function."""
    ranges = _body_ranges(view, entry)
    if not _span_contains(ranges, compare_address - 8, 32):
        return False
    local = view.instructions(compare_address - 8, 32)
    if len(local) != 8 or any(ins.address != compare_address - 8 + n * 4
                               for n, ins in enumerate(local)):
        return False
    branch = local[3]
    if branch.mnemonic != 'bls' or _immediate(branch, 0) is None:
        return False
    target = _immediate(branch, 0)
    if not _span_contains(ranges, target, 8):
        return False
    nearby = local + view.instructions(target, 8)
    return any(site['compare'] == compare_address
               for site in _candidates(nearby, ranges))


def discover(corpus):
    """Return every fully checked target compare site and its continuation."""
    source = Corpus(SOURCE_FIRMWARE, families=corpus.families,
                    index_path=corpus.index_path)
    source_row, source_view, source_site, source_pin = _named_source(source)
    target_hits = []
    for unit in registry.unit_names(corpus.entry):
        view = corpus.in_unit(unit)
        _complete_unit(view)
        complete_functions = {}
        for entry, compare_address in _candidate_function_entries(view):
            if not _local_candidate(view, entry, compare_address):
                continue
            if entry in complete_functions:
                continue
            code, ranges, pin = _code(view, entry)
            complete_functions[entry] = (code, ranges, pin)
        for code, ranges, pin in complete_functions.values():
            for site in _candidates(code, ranges):
                target_hits.append(dict(site=site, function=pin))
    candidates = []
    for hit in target_hits:
        target_row = corpus.families.find(
            firmware=corpus.entry['id'], unit=hit['function']['unit'],
            address=hit['function']['address'])
        if len(target_row) != 1:
            raise ValueError('Bitmap-admission target function is not uniquely indexed')
        candidates.append(dict(
            firmware=corpus.entry['id'], family=target_row[0]['family'],
            function=hit['function'], site=hit['site'],
            callers=_direct_callers(
                corpus, hit['function']['address'], hit['function']['unit'])))
    proof = dict(
        name='BITMAP_VARIANT_ADMISSION',
        firmware=corpus.entry['id'],
        firmware_sha256=corpus.entry['source']['sha256'],
        source=dict(firmware=source.entry['id'], name=SOURCE_FUNCTION,
                    family=source_row['family'],
                    function=source_pin, site=source_site),
        candidates=candidates)
    # Bind the full checked candidate set into the result so a later generator
    # can detect a candidate dropped between discovery and code generation.
    proof['schema'] = 1
    proof['complete'] = True
    proof['candidate_count'] = len(candidates)
    proof['proof_sha256'] = hashlib.sha256(json.dumps(
        proof, sort_keys=True, separators=(',', ':')).encode()).hexdigest()
    return proof


def locate(corpus):
    """Return the unique checked target site, refusing ambiguous candidates."""
    proof = discover(corpus)
    candidates = proof['candidates']
    if len(candidates) != 1:
        detail = ', '.join(
            f"{candidate['function']['unit']}:{candidate['function']['address']:#x}"
            f"@{candidate['site']['compare']:#x}" for candidate in candidates)
        suffix = f' ({detail})' if detail else ''
        raise ValueError(
            f'Target has {len(candidates)} unique bitmap-admission role candidates{suffix}')
    return dict(name=proof['name'], source=proof['source'], target=candidates[0])
