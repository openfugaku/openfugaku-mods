"""Static AArch64 stock reservations; never a proof of free mod memory.

Function seeds select candidates only. Instruction contracts decode every
reservation boundary from the selected image; no firmware is executed.
"""
import hashlib
import json
import struct

from .firmware_image import FirmwareImage
from tools import firmware_registry as registry


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def body(image, entry, maximum=0x1000):
    ranges = image.function_ranges(entry)
    if len(ranges) != 1 or ranges[0][0] != entry:
        raise ValueError('Reservation contract requires one complete function')
    end = ranges[0][1]
    if not 0 < end-entry <= maximum:
        raise ValueError('Reservation function exceeds its bounded contract')
    raw = image.read(entry, end-entry)
    code = image.instructions(entry, len(raw))
    if len(code)*4 != len(raw):
        raise ValueError('Incomplete AArch64 instruction decoding')
    return code, dict(entry=entry, end=end, sha256=digest(raw), unit=image.unit)


def _shape(code, expected):
    """Check nonrelocatable operands; None leaves a decoded immediate to validate."""
    if len(code) != len(expected):
        raise ValueError('Reservation instruction contract length differs')
    for ins, (mnemonic, operands) in zip(code, expected):
        if ins.mnemonic != mnemonic or operands is not None and ins.op_str != operands:
            raise ValueError('Reservation instruction contract differs')


def main_heap(image, entry):
    """sbrk: initial cursor, checked exclusive end, and a 32-byte guard.

    Match the entire success/error control flow. In particular the checked sum
    and the stored cursor must use the same incoming increment, and the load
    and store must address the same eight-byte cursor cell.
    """
    code, proof = body(image, entry, 0x100)
    _shape(code, [
        ('mov', 'x4, x0'), ('adrp', None), ('ldr', None),
        ('add', 'x3, x1, #0x20'), ('add', 'x3, x0, x3'),
        ('adrp', None), ('add', None), ('cmp', 'x3, x2'),
        ('b.hi', None), ('add', 'x1, x0, x1'), ('adrp', None),
        ('str', None), ('ret', ''), ('mov', 'w0, #0xc'),
        ('str', 'w0, [x4]'), ('mov', 'x0, #-1'), ('b', None)])
    for index, register in ((1, 'x0'), (5, 'x2'), (10, 'x2')):
        if code[index].reg_name(code[index].operands[0].reg) != register:
            raise ValueError('Heap page register differs')
    load, store, limit = code[2], code[11], code[6]
    for ins, register, base in ((load, 'x0', 'x0'), (store, 'x1', 'x2')):
        ops = ins.operands
        if (len(ops) != 2 or ops[1].type != 3 or ins.writeback or
                ins.reg_name(ops[0].reg) != register or
                ins.reg_name(ops[1].mem.base) != base or ops[1].mem.index):
            raise ValueError('Heap cursor access differs')
    ops = limit.operands
    if (len(ops) != 3 or limit.reg_name(ops[0].reg) != 'x2' or
            limit.reg_name(ops[1].reg) != 'x2' or ops[2].type != 2):
        raise ValueError('Heap limit construction differs')
    cell = code[1].operands[1].imm + load.operands[1].mem.disp
    if cell != code[10].operands[1].imm + store.operands[1].mem.disp:
        raise ValueError('Heap cursor load/store disagree')
    if (code[8].operands[0].imm != code[13].address or
            code[16].operands[0].imm != code[12].address):
        raise ValueError('Heap rejection control flow differs')
    raw = image.read(cell, 8)
    start = int.from_bytes(raw, 'little')
    end = code[5].operands[1].imm + (ops[2].imm << ops[2].shift.value)
    if not 0 < start < end < 1 << 64 or end-start <= 32:
        raise ValueError('Invalid heap bounds')
    proof['cursor'] = dict(address=cell, size=8, sha256=digest(raw))
    return dict(address=start, size=end-start, cursor_cell=cell, end_guard=32), proof


def language_font_bank(image, entry):
    """Bound all rows of the 24-byte flash-page/source/destination selector."""
    code, proof = body(image, entry, 0x100)
    _shape(code, [
        ('cmp', None), ('b.hi', None), ('stp', 'x29, x30, [sp, #-0x10]!'),
        ('mov', 'x29, sp'), ('adrp', None), ('add', None), ('mov', 'w0, w0'),
        ('mov', 'x2, #0x18'), ('mul', 'x0, x0, x2'), ('add', 'x4, x1, x0'),
        ('ldr', 'w0, [x1, x0]'), ('mov', 'w3, #0'), ('ldr', 'x2, [x4, #0x10]'),
        ('ldr', 'w1, [x4, #8]'), ('lsr', None), ('bl', None),
        ('ldp', 'x29, x30, [sp], #0x10'), ('ret', ''), ('mov', 'w0, #-0x1e'), ('ret', '')])
    cmp, page, low = code[0].operands, code[14].operands, code[5].operands
    if (code[0].reg_name(cmp[0].reg) != 'w0' or cmp[1].type != 2 or
            not 0 <= cmp[1].imm < 128 or code[1].operands[0].imm != code[18].address):
        raise ValueError('Font selector bound/control flow differs')
    if (code[4].reg_name(code[4].operands[0].reg) != 'x1' or
            [code[5].reg_name(o.reg) for o in low[:2]] != ['x1', 'x1'] or
            low[2].type != 2 or low[2].shift.value):
        raise ValueError('Font table construction differs')
    if ([code[14].reg_name(o.reg) for o in page[:2]] != ['w0', 'w0'] or
            page[2].type != 2 or not 0 < page[2].imm < 32):
        raise ValueError('Font page shift differs')
    table = code[4].operands[1].imm + low[2].imm
    count, shift = cmp[1].imm+1, page[2].imm
    # Verify that the called wrapper converts the page count to a byte count
    # in w2, and passes the destination unchanged in x1.
    transfer, transfer_proof = body(image, code[15].operands[0].imm, 0x100)
    _shape(transfer, [
        ('mov', 'w3, w1'), ('mov', 'x1, x2'), ('adrp', None), ('ldr', None),
        ('cmp', 'w2, #1'), ('b.ne', None), ('stp', 'x29, x30, [sp, #-0x10]!'),
        ('mov', 'x29, sp'), ('lsl', f'w2, w3, #{hex(shift)}'),
        ('lsl', f'w0, w0, #{hex(shift)}'), ('bl', None),
        ('ldp', 'x29, x30, [sp], #0x10'), ('ret', ''), ('mov', 'w0, #-0xff'), ('ret', '')])
    load = transfer[3]
    if (transfer[2].reg_name(transfer[2].operands[0].reg) != 'x2' or
            len(load.operands) != 2 or load.operands[1].type != 3 or load.writeback or
            load.reg_name(load.operands[0].reg) != 'w2' or
            load.reg_name(load.operands[1].mem.base) != 'x2' or load.operands[1].mem.index):
        raise ValueError('Font transfer readiness access differs')
    if transfer[5].operands[0].imm != transfer[13].address:
        raise ValueError('Font transfer rejection control flow differs')
    raw = image.read(table, count*24)
    rows = list(struct.iter_unpack('<QQQ', raw))
    destinations = {destination for _, _, destination in rows}
    if len(destinations) != 1:
        raise ValueError('Font rows do not share one destination')
    for source, pages, destination in rows:
        if (source >= 1 << 32 or source % (1 << shift) or
                not 0 < pages < 1 << (32-shift) or not destination):
            raise ValueError('Invalid font page row or 32-bit count overflow')
    address, size = destinations.pop(), max(row[1] for row in rows) << shift
    if address+size >= 1 << 64:
        raise ValueError('Font bank address overflow')
    proof.update(table=dict(address=table, size=len(raw), sha256=digest(raw)),
                 transfer=transfer_proof)
    return dict(address=address, size=size, table=table, page_bytes=1 << shift,
                rows=[dict(source=s, pages=p) for s, p, _ in rows]), proof


def font_library(image, entry, fill_entry):
    """Decode the unconditional initial clear of a hash-reviewed font initializer.

    The separately hash-checked fill implementation is a semantic seed, not an
    arbitrary BL assumed to be memset. Its entire stream (including SIMD
    constants) is checked by SeedImage before this operation is available.
    """
    code, proof = body(image, entry)
    _shape(code[:10], [
        ('stp', 'x29, x30, [sp, #-0x30]!'), ('mov', 'x29, sp'),
        ('stp', 'x19, x20, [sp, #0x10]'), ('mov', 'w19, w0'),
        ('str', 'wzr, [sp, #0x2c]'), ('mov', None), ('mov', 'w1, #0'),
        ('mov', None), ('movk', None), ('bl', None)])
    calls = list(image.call_arguments(entry, 40))
    if len(calls) != 1 or calls[0][1] != fill_entry:
        raise ValueError('Font clear does not call the checked fill primitive')
    _, _, args = calls[0]
    address, size = args.get('x0', 0), args.get('x2', 0)
    if args.get('x1') != 0 or not 0 < address < address+size < 1 << 64 or size < 0x4000:
        raise ValueError('Font clear lacks constant DRAM bounds')
    _, fill_proof = body(image, fill_entry)
    proof['fill'] = fill_proof
    return dict(address=address, size=size, clear_site=calls[0][0], clear_target=fill_entry), proof


class SeedImage(FirmwareImage):
    """Explicit firmware facts extend inspection to a hash-checked lazy stream.

    Facts live beside the firmware registry entry. They are not generated
    corpus edits, and do not alter the emulator's or registry's load mapping.
    """
    def __init__(self, firmware_id, facts):
        super().__init__(firmware_id)
        if facts['firmware_id'] != firmware_id or facts['firmware_sha256'] != self.entry['source']['sha256']:
            raise ValueError('Memory reservation facts identify a different firmware')
        self.seeds = facts['functions']
        self.unavailable = {}
        for mapping in facts.get('additional_streams', []):
            try:
                specs = [s for s in self.entry['unpack']['streams'] if s['name'] == mapping['name']]
                if len(specs) != 1:
                    raise ValueError('Unregistered reservation stream')
                spec = specs[0]
                raw = (registry.path(self.entry, 'mapped') / (spec['name']+'.bin')).read_bytes()
                if len(raw) != spec['decoded_size'] or digest(raw) != spec['sha256']:
                    raise ValueError('Reservation stream hash/size differs')
                base = mapping['address']
                if any(base < b+len(d) and b < base+len(raw) for b, d in self.regions):
                    raise ValueError('Reservation stream overlaps a mapped region')
                self.regions.append((base, raw))
            except (OSError, ValueError) as error:
                # Never expose a host filename in the public generation report.
                self.unavailable[mapping['name']] = type(error).__name__

    def function_ranges(self, entry):
        seeds = [s for s in self.seeds.values() if s['address'] == entry]
        if len(seeds) != 1:
            raise ValueError('Missing unique hash-reviewed reservation function')
        seed = seeds[0]
        raw = self.read(entry, seed['size'])
        if digest(raw) != seed['sha256']:
            raise ValueError('Reservation function seed hash differs')
        return ((entry, entry+len(raw)),)


def locate(image, *, facts=None):
    """Catalog-compatible fixed exclusions; deliberately no free-memory candidates."""
    if image.arch != 'aarch64' or image.entry['generation']['processor'] != 'X-Processor 5':
        raise ValueError('Memory reservation locator requires an X-Processor 5 image')
    if facts is None:
        path = image.entry['_dir'] / 'memory-reservations-facts.json'
        if not path.is_file():
            raise ValueError('No reviewed AArch64 memory reservation seeds')
        facts = json.loads(path.read_text())
        image = SeedImage(image.entry['id'], facts)
    seeds = facts['functions']
    reservations, proofs, failures = [], {}, []
    for name, probe in (
            ('main_heap', lambda: main_heap(image, seeds['main_heap']['address'])),
            ('font_library', lambda: font_library(image, seeds['font_library']['address'],
                                                seeds['fill_bytes']['address'])),
            ('language_fonts', lambda: language_font_bank(image, seeds['language_fonts']['address']))):
        try:
            value, proof = probe()
        except (ValueError, KeyError, OSError) as error:
            reason = str(error) if isinstance(error, ValueError) else 'Required reservation input is unavailable'
            failures.append(dict(locator=name, reason=reason))
        else:
            reservations.append(dict(name=name, **value))
            proofs[name] = proof
    if not reservations:
        raise ValueError('No AArch64 fixed reservations were verified')
    ceiling = 1 << (max(r['address']+r['size'] for r in reservations)-1).bit_length()
    return dict(format_version=1, firmware_id=image.entry['id'],
                firmware_sha256=image.entry['source']['sha256'], dram_size=ceiling,
                dram_size_basis='Power-of-two analysis ceiling of located reservations; not installed RAM',
                fixed_reservations=reservations, fixed_proofs=proofs, locator_failures=failures,
                candidate_free_ranges=[], outside_known_reservations=[], emulator_confirmed=False,
                limits=['Static exclusions only; all unclassified memory remains unavailable',
                        'No recording-buffer inventory or qualified AArch64 mod target',
                        'No camera or emulator execution'])
