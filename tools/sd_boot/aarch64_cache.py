"""Locate raw caches whose stock loader is skipped by the cold RAM-boot flag."""
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
from capstone.arm64 import ARM64_OP_IMM, ARM64_OP_MEM

from .image import sha


def locate(regions, table_address):
    md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    md.detail = True

    def read(address, size):
        found = [raw[address-base:address-base+size] for base, raw in regions
                 if base <= address and address+size <= base+len(raw)]
        if len(found) != 1:
            raise ValueError('Cache proof must lie in one initialized stock region')
        return found[0]

    def decode(address, size):
        result = list(md.disasm(read(address, size), address))
        if len(result)*4 != size:
            raise ValueError('Incomplete AArch64 cache proof instructions')
        return result

    def sequence(ins, at, expected):
        return [(i.mnemonic, i.op_str) for i in ins[at:at+len(expected)]] == expected

    def call(ins):
        if ins.mnemonic != 'bl' or ins.operands[0].type != ARM64_OP_IMM:
            raise ValueError('Expected direct cache call')
        return ins.operands[0].imm

    def pair(ins, at, register):
        first, second = ins[at:at+2]
        if (first.mnemonic != 'adrp' or first.op_str.split(',')[0] != register
                or first.operands[1].type != ARM64_OP_IMM
                or second.mnemonic != 'add' or second.op_str.split(', ')[:2] != [register, register]
                or second.operands[2].type != ARM64_OP_IMM or second.operands[2].shift.value
                or not 0 <= second.operands[2].imm < 4096):
            raise ValueError('Expected cache address ADRP/ADD pair')
        return first.operands[1].imm+second.operands[2].imm

    def pin(address, size):
        return dict(address=address, size=size, sha256=sha(read(address, size)))

    found = []
    # Filter the small gate/return sequence before decoding candidate bodies.
    prefix = bytes.fromhex('fd7bbfa9fd030091')
    gate = bytes.fromhex('e103002a0000805261000034fd7bc1a8c0035fd6')
    for base, raw in regions:
        at = raw.find(prefix)
        while at >= 0:
            start, at = base+at, raw.find(prefix, at+4)
            if start & 3 or start+64 > base+len(raw) or read(start+12, 20) != gate:
                continue
            try:
                ins = decode(start, 64)
                if not sequence(ins, 15, [('b', f'#{start+24:#x}')]):
                    continue
                getter = call(ins[2])
                flag = decode(getter, 12)
                if (flag[0].mnemonic != 'adrp' or flag[0].op_str.split(',')[0] != 'x0'
                        or flag[1].mnemonic != 'ldr' or flag[1].op_str.split(',')[0] != 'w0'
                        or flag[1].operands[1].type != ARM64_OP_MEM
                        or flag[1].reg_name(flag[1].operands[1].mem.base) != 'x0'
                        or flag[1].operands[1].mem.index
                        or flag[1].writeback
                        or flag[0].operands[1].imm+flag[1].operands[1].mem.disp != table_address+0x10
                        or not sequence(flag, 2, [('ret', '')])):
                    continue
                size, destination, offset = (pair(ins, n, reg) for n, reg in
                                             [(8, 'x2'), (10, 'x1'), (12, 'x0')])
                wrapper = call(ins[14])
                copy = decode(wrapper, 76)
                if (not sequence(copy, 0, [('stp', 'x29, x30, [sp, #-0x20]!'), ('mov', 'x29, sp'),
                                          ('stp', 'x19, x20, [sp, #0x10]'), ('mov', 'x19, x1')])
                        or copy[4].mnemonic != 'mov' or copy[4].op_str.split(',')[0] != 'w1'
                        or copy[4].operands[1].type != ARM64_OP_IMM
                        or not sequence(copy, 5, [('cmp', 'x0, x1'), ('b.hi', f'#{wrapper+68:#x}'),
                                                 ('mov', 'w20, w2')])
                        or not sequence(copy, 9, [('mov', 'w3, #1'), ('mov', 'w2, w20'),
                                                 ('mov', 'x1, x0'), ('mov', 'x0, x19')])
                        or not sequence(copy, 14, [('ldp', 'x19, x20, [sp, #0x10]'),
                                                  ('ldp', 'x29, x30, [sp], #0x20'), ('ret', ''),
                                                  ('mov', 'w0, #-0x1e'), ('b', f'#{wrapper+56:#x}')])):
                    continue
                translator = call(copy[8])
                translate = decode(translator, 12)
                if (translate[0].mnemonic != 'mov' or translate[0].op_str.split(',')[0] != 'x1'
                        or translate[0].operands[1].type != ARM64_OP_IMM
                        or translate[0].operands[1].imm != 0xf0000000
                        or not sequence(translate, 1, [('add', 'x0, x0, x1'), ('ret', '')])):
                    continue
                transport = call(copy[13])
                descriptor = decode(transport, 48)
                if (not sequence(descriptor, 0, [('stp', 'x29, x30, [sp, #-0x30]!'), ('mov', 'x29, sp'),
                        ('str', 'x0, [sp, #0x10]'), ('str', 'x1, [sp, #0x18]'),
                        ('str', 'w2, [sp, #0x20]'), ('str', 'w3, [sp, #0x24]'), ('mov', 'w0, #1'),
                        ('str', 'w0, [sp, #0x28]'), ('add', 'x0, sp, #0x10')])
                        or not sequence(descriptor, 10, [('ldp', 'x29, x30, [sp], #0x30'), ('ret', '')])):
                    continue
                # Its descriptor dispatcher is a real mapped callee, not an
                # unresolved address inferred from a pseudocode signature.
                read(call(descriptor[9]), 4)
                if (destination - table_address not in (0x800, 0x1000) or size <= 0 or size & 7
                        or offset & 0xfff or offset+size > (copy[4].operands[1].imm & 0xffffffff)+1):
                    continue
                found.append(dict(address=destination, size=size, flash_offset=offset,
                    ram_boot_flag=table_address+0x10, loader=pin(start, 64), flag_reader=pin(getter, 12),
                    copy_wrapper=pin(wrapper, 76), flash_translator=pin(translator, 12),
                    read_descriptor=pin(transport, 48)))
            except ValueError:
                continue
    if len(found) != 1:
        raise ValueError('No unique AArch64 cold RAM-boot cache preload proof')
    return found
