"""Check the code core 1 runs: no floating point (lib/core1-job, "No floating point") and no
stores into cache lines the other core's storage shares (decomp/mods/README.md, "Variables").

FM_CORE1_CODE records each function core 1 runs. From those, this follows the direct calls and jumps in
the linked code, and the subscribers of every event that code emits (its constants name the event's
subscriber range). A call through a pointer cannot be followed: the function behind it needs its own
record.

The two cores' L1 data caches are not coherent. A store from core 1 to ordinary cached storage leaves a
dirty copy of the whole 32-byte line in core 1's cache; when that copy is written back it overwrites
whatever CPU0 stored meanwhile in the rest of the line (DIGITAL CROP lost its choice to an event counter
written on core 1 in the same line, X-E2S, 2026-12-20). So core 1 code may store only to shared storage
(X70_SHARED, the uncached alias) or to an object that owns every line it touches. Event dispatch
increments each subscriber's call counter, so a counter of an event core 1 emits must be shared storage.
Stores through pointers the code was passed (planes, job buffers) are the caller's protocol
(lib/core1-job, "Ownership rule") and are not followed here."""
from bisect import bisect_left, bisect_right
import io
import struct
from typing import NamedTuple

SECTION = '.x70mod.core1_code'
LINE = 32
UNCACHED = 0x40000000
EVENT_START = '__start_fm_ev_'
SUBSCRIBER_BYTES = 16  # FM_Subscriber: handler, counters, name, startup


def floating_point(word):
    """A32 VFP or Advanced SIMD: both need the unit, integer vectors too."""
    if word >> 28 == 15:
        return word >> 25 & 7 == 1 or word >> 24 & 15 == 4 and not word >> 20 & 1
    return word >> 24 & 15 in (12, 13, 14) and word >> 8 & 15 in (10, 11)


def branch(address, word):
    if word >> 28 != 15 and word >> 24 & 15 in (10, 11):
        return address + 8 + ((word & 0xffffff ^ 0x800000) - 0x800000) * 4
    return None


ARM_ENTRY = 0xe51ff004  # ldr pc, [pc, #-4]: an ARM entry or linker veneer, its target in the next word
CORE_INDEX = 'FM_Tasks_core'


class Instruction(NamedTuple):
    """One decoded instruction. word: the A32 word, a T32 instruction's first halfword << 16 | its second, or a T16
    halfword. conditional: an A32 condition other than always, a Thumb conditional branch, CBZ/CBNZ or an
    instruction in an IT block. target: a direct branch's destination with bit 0 clear (a veneer's or ARM entry's
    literal too); call: BL or BLX immediate."""
    at: int
    word: int
    size: int
    thumb: bool
    conditional: bool = False
    target: int | None = None
    call: bool = False


def _signed(value, bits):
    return (value ^ 1 << bits - 1) - (1 << bits - 1)


def thumb_branch(at, word, size):
    """(target, call, conditional) of a Thumb B, B<c>, CBZ/CBNZ, B.W, B<c>.W, BL or BLX immediate, else None."""
    if size == 2:
        if word & 0xf000 == 0xd000 and word >> 8 & 15 < 14:
            return at + 4 + _signed(word & 0xff, 8) * 2, False, True
        if word & 0xf800 == 0xe000:
            return at + 4 + _signed(word & 0x7ff, 11) * 2, False, False
        if word & 0xf500 == 0xb100:
            return at + 4 + ((word >> 9 & 1) << 6 | (word >> 3 & 31) << 1), False, True
        return None
    first, second = word >> 16, word & 0xffff
    if first & 0xf800 != 0xf000 or not second & 0x8000:
        return None
    sign, j1, j2, kind = first >> 10 & 1, second >> 13 & 1, second >> 11 & 1, second & 0x5000
    if kind == 0:
        if first >> 7 & 7 == 7:
            return None  # condition 111x: miscellaneous control, not a branch
        offset = _signed(sign << 20 | j2 << 19 | j1 << 18 | (first & 0x3f) << 12 | (second & 0x7ff) << 1, 21)
        return at + 4 + offset, False, True
    offset = _signed(sign << 24 | (1 ^ j1 ^ sign) << 23 | (1 ^ j2 ^ sign) << 22 | (first & 0x3ff) << 12
                     | (second & 0x7ff) << 1, 25)
    if kind == 0x1000:
        return at + 4 + offset, False, False
    if kind == 0x5000:
        return at + 4 + offset, True, False
    return ((at + 4) & ~3) + (offset & ~3), True, False  # BLX to A32


def thumb_wide_immediate(first, second):
    """imm16 of a T32 MOVW/MOVT."""
    return (first & 15) << 12 | (first >> 10 & 1) << 11 | (second >> 12 & 7) << 8 | second & 0xff


def thumb_expand_immediate(first, second):
    """ThumbExpandImm of a T32 data-processing (modified immediate) instruction."""
    imm12 = (first >> 10 & 1) << 11 | (second >> 12 & 7) << 8 | second & 0xff
    imm8 = imm12 & 0xff
    if not imm12 >> 10:
        return (imm8, imm8 * 0x00010001, imm8 * 0x01000100, imm8 * 0x01010101)[imm12 >> 8 & 3]
    value, rotate = 0x80 | imm8 & 0x7f, imm12 >> 7
    return (value >> rotate | value << (32 - rotate)) & 0xffffffff


def instruction_floating_point(ins):
    """VFP or Advanced SIMD in either instruction set."""
    if not ins.thumb:
        return floating_point(ins.word)
    if ins.size == 2:
        return False
    first, second = ins.word >> 16, ins.word & 0xffff
    return (first & 0xef00 == 0xef00 or first & 0xff10 == 0xf900
            or first & 0xec00 == 0xec00 and second >> 9 & 7 == 5)


def instruction_indirect(ins):
    """A call or jump through a register (indirect, for Thumb too): BLX rm, BX rm other than lr or pc (bx pc is a
    veneer's switch to A32), MOV pc, rm, a load into pc other than a return from the stack."""
    if not ins.thumb:
        return indirect(ins.word)
    word = ins.word
    if ins.size == 2:
        if word & 0xff87 == 0x4700:
            return word >> 3 & 15 not in (14, 15)
        return word & 0xff87 in (0x4780, 0x4687)
    first, second = word >> 16, word & 0xffff
    if first & 0xfff0 in (0xf8d0, 0xf850) and second >> 12 == 15:
        return first & 15 not in (13, 15)
    if first & 0xffd0 in (0xe890, 0xe910) and second & 0x8000:
        return first & 15 != 13
    return False


def instruction_exits(ins):
    """Whether an instruction leaves its function other than by a direct branch (exits, for Thumb too): a return or
    a write to pc the walk cannot follow (a jump table, a call through a register)."""
    if not ins.thumb:
        return exits(ins.word)
    word = ins.word
    if ins.size == 2:
        return word & 0xff00 == 0xbd00 or word & 0xff80 == 0x4700 or word & 0xff87 in (0x4687, 0x4487)
    first, second = word >> 16, word & 0xffff
    return (first & 0xfff0 in (0xf8d0, 0xf850) and second >> 12 == 15
            or first & 0xffd0 in (0xe890, 0xe910) and bool(second & 0x8000)
            or first & 0xfff0 == 0xe8d0 and second & 0xffe0 == 0xf000)


def instruction_stores(ins):
    """The base register of a store (stores, for Thumb too), or None."""
    if not ins.thumb:
        return stores(ins.word)
    word = ins.word
    if ins.size == 2:
        if word & 0xf800 in (0x6000, 0x7000, 0x8000) or word & 0xfe00 in (0x5000, 0x5200, 0x5400):
            return word >> 3 & 7
        if word & 0xf800 == 0x9000 or word & 0xfe00 == 0xb400:
            return 13
        if word & 0xf800 == 0xc000:
            return word >> 8 & 7
        return None
    first, second = word >> 16, word & 0xffff
    if first & 0xfe00 == 0xf800 and not first & 0x110 and first >> 5 & 3 != 3:  # STR(B/H).W
        return first & 15
    if first & 0xfff0 == 0xe840 or first & 0xfff0 == 0xe8c0 and second & 0xf0 in (0x40, 0x50, 0x70):  # STREX
        return first & 15
    if first & 0xfe50 == 0xe840 and (first >> 8 & 1 or first >> 5 & 1):  # STRD
        return first & 15
    if first & 0xfe50 == 0xe800 and first >> 7 & 3 in (1, 2):  # STM
        return first & 15
    return None


MPIDR_MASK, MPIDR_READ = 0x0fff0fff, 0x0e100fb0  # mrc p15, 0, rN, c0, c0, 5 (any condition)
DBGDSAR_READ = 0x0e120e10                         # mrc p14, 0, rN, c2, c0, 0: EXR II's core identity


def reads_core_identity(ins):
    """mrc p14, 0, rN, c2, c0, 0 (DBGDSAR) in either instruction set: EXR II's cores read 0x4003 (CPU0) and 0x5003
    (core 1) there, as measured on a camera."""
    if ins.thumb:
        return ins.size == 4 and ins.word >> 16 == 0xee12 and ins.word & 0x0fff == 0x0e10
    return ins.word & MPIDR_MASK == DBGDSAR_READ


NONE, PC24, ABS32, REL32, CALL, JUMP24, V4BX, PREL31, MOVW, MOVT = 0, 1, 2, 3, 28, 29, 40, 42, 43, 44
THM_CALL, THM_JUMP24, THM_MOVW, THM_MOVT, THM_JUMP19, THM_JUMP6, THM_JUMP11, THM_JUMP8 = 10, 30, 47, 48, 51, 52, 102, 103
THUMB_BRANCHES = (THM_CALL, THM_JUMP24, THM_JUMP19, THM_JUMP6, THM_JUMP11, THM_JUMP8)
LINES_START = '__x70mod_lines_start'


def relocations(elf):
    """(place, type, symbol name) of every relocation into an allocated section of a linked image (the mods link
    with --emit-relocs), sorted by place."""
    symbols = list(elf.get_section_by_name('.symtab').iter_symbols())
    sections = list(elf.iter_sections())
    rows = []
    for section in sections:
        if section['sh_type'] != 'SHT_REL' or not sections[section['sh_info']]['sh_flags'] & 2:
            continue
        for relocation in section.iter_relocations():
            rows.append((relocation['r_offset'], relocation['r_info_type'], symbols[relocation['r_info_sym']].name))
    return sorted(rows)


def branch_target(at, word):
    target = at + 8 + ((word & 0xffffff ^ 0x800000) - 0x800000) * 4
    return target + 2 * (word >> 24 & 1) if word >> 28 == 15 else target  # BLX immediate: H bit


def movw_immediate(word):
    return word >> 4 & 0xf000 | word & 0xfff


def indirect(word):
    """A call or jump through a register: BLX rm, BX rm other than lr, MOV pc, rm, a load into pc other than a
    pc-relative jump table or a return from the stack."""
    if word >> 28 == 15:
        return False
    if word & 0x0ffffff0 == 0x012fff30:
        return True
    if word & 0x0ffffff0 == 0x012fff10:
        return word & 15 != 14
    if word & 0x0fe0fff0 == 0x01a0f000:
        return True
    if word & 0x0c10f000 == 0x0410f000:  # LDR pc, [rn, ...]
        return word >> 16 & 15 not in (13, 15)
    if word & 0x0e108000 == 0x08108000:  # LDM rn, {..., pc}
        return word >> 16 & 15 != 13
    return False


def _immediate(word):
    rotate = (word >> 8 & 15) * 2
    value = word & 0xff
    return (value >> rotate | value << (32 - rotate)) & 0xffffffff


def accesses(instructions, read, arguments=None):
    """Addresses one function forms from constants, as (address, at, store) rows; with `arguments`, also
    {call address: the constant in r0 at that call, or None}, a call's first argument.

    `instructions` are the function's decoded A32 and Thumb instructions (Image.code) and `read(address)` reads a
    literal. A register holds a constant from a literal load or a MOVW/MOVT pair, and keeps it through MOV and
    ADD/SUB of an immediate; each load or store with an immediate offset from it is an access, and each constant
    itself is a reference (store False). A branch target or any other write to the register forgets it: a path that
    enters there may hold something else."""
    rows, known, items = [], {}, list(instructions)
    targets = {ins.target for ins in items}

    def forget(*registers):
        for register in registers:
            known.pop(register, None)

    def access(rn, offset, at, store, pre, writeback):
        if rn in known and rn != 15:
            rows.append(((known[rn] + (offset if pre else 0)) & 0xffffffff, at, store))
        if writeback or not pre:
            forget(rn)

    def literal(rd, at, place):
        value = read(place)
        forget(rd)
        if value is not None:
            known[rd] = value
            rows.append((value, at, False))

    def add(rd, rn, step, at):
        if rn in known and rn != 15 and rd != 15:
            known[rd] = (known[rn] + step) & 0xffffffff
            rows.append((known[rd], at, False))
        else:
            forget(rd)

    def call(ins):
        if arguments is not None:
            arguments[ins.at] = known.get(0)
        if ins.call:
            forget(0, 1, 2, 3, 12, 14)

    def thumb16(ins):
        word, at = ins.word, ins.at
        if word & 0xf800 == 0x4800:  # LDR rt, [pc, #imm8]
            literal(word >> 8 & 7, at, ((at + 4) & ~3) + (word & 0xff) * 4)
        elif word & 0xff00 == 0x4600 or word & 0xffc0 == 0:  # MOV rd, rm; MOVS rd, rm
            rd, rm = (word >> 4 & 8 | word & 7, word >> 3 & 15) if word & 0xff00 == 0x4600 else (word & 7, word >> 3 & 7)
            if rd != 15:
                if rm in known and rm != 15:
                    known[rd] = known[rm]
                else:
                    forget(rd)
        elif word & 0xfc00 == 0x1c00:  # ADDS/SUBS rd, rn, #imm3
            step = word >> 6 & 7
            add(word & 7, word >> 3 & 7, -step if word & 0x200 else step, at)
        elif word & 0xf000 == 0x3000:  # ADDS/SUBS rdn, #imm8
            step = word & 0xff
            add(word >> 8 & 7, word >> 8 & 7, -step if word & 0x800 else step, at)
        elif word & 0xe000 == 0x6000 or word & 0xf000 == 0x8000:  # LDR/STR(B/H) rt, [rn, #imm5]
            scale = {0x6000: 4, 0x7000: 1, 0x8000: 2}[word & 0xf000]
            load = word >> 11 & 1
            access(word >> 3 & 7, (word >> 6 & 31) * scale, at, not load, True, False)
            if load:
                forget(word & 7)
        elif word & 0xf000 == 0x9000:  # LDR/STR rt, [sp, #imm8]
            if word & 0x800:
                forget(word >> 8 & 7)
        elif word & 0xf000 == 0x5000:  # LDR/STR(B/H/SB/SH) rt, [rn, rm]
            if word >> 9 & 7 >= 3:
                forget(word & 7)
        elif word & 0xf000 == 0xc000:  # STMIA/LDMIA rn!, {...}
            rn, load = word >> 8 & 7, word & 0x800
            if rn in known:
                rows.append((known[rn], at, not load))
            forget(rn)
            if load:
                forget(*(register for register in range(8) if word >> register & 1))
        elif word & 0xfe00 == 0xbc00:  # POP
            forget(*(register for register in range(8) if word >> register & 1))
        elif ins.target is not None or word & 0xff87 == 0x4780:  # B, B<c>, CBZ/CBNZ; BLX rm
            if ins.target is None or not ins.conditional:
                call(ins._replace(call=ins.target is None))
        elif word < 0x2000 or word & 0xf800 in (0x2000, 0xa000, 0xa800):  # shifts, add/sub reg, MOVS #, ADR, ADD sp
            forget(word & 7 if word < 0x2000 else word >> 8 & 7)
        elif word & 0xfc00 == 0x4000:  # data processing; TST, CMP and CMN write nothing
            if word >> 6 & 15 not in (8, 10, 11):
                forget(word & 7)
        elif word & 0xff00 == 0x4400:  # ADD rdn, rm
            forget(word >> 4 & 8 | word & 7)
        elif word & 0xff00 in (0xb200, 0xba00):  # extend, reverse
            forget(word & 7)

    def thumb32(ins):
        at, first, second = ins.at, ins.word >> 16, ins.word & 0xffff
        rd = second >> 8 & 15
        if first & 0xff7f == 0xf85f:  # LDR rt, [pc, #imm12]
            offset = second & 0xfff
            literal(second >> 12, at, ((at + 4) & ~3) + (offset if first & 0x80 else -offset))
        elif first & 0xfbf0 == 0xf240 and not second & 0x8000:  # MOVW
            known[rd] = thumb_wide_immediate(first, second)
        elif first & 0xfbf0 == 0xf2c0 and not second & 0x8000:  # MOVT
            if rd in known:
                known[rd] = known[rd] & 0xffff | thumb_wide_immediate(first, second) << 16
                rows.append((known[rd], at, False))
        elif first & 0xfbe0 in (0xf100, 0xf1a0) and not second & 0x8000:  # ADD/SUB(S).W rd, rn, #const
            step = thumb_expand_immediate(first, second)
            if rd != 15:
                add(rd, first & 15, -step if first & 0xfbe0 == 0xf1a0 else step, at)
        elif first & 0xfbf0 in (0xf200, 0xf2a0) and not second & 0x8000:  # ADDW/SUBW rd, rn, #imm12
            step = (first >> 10 & 1) << 11 | (second >> 12 & 7) << 8 | second & 0xff
            add(rd, first & 15, -step if first & 0xfbf0 == 0xf2a0 else step, at)
        elif (first & 0xfe00 == 0xf800 and first >> 5 & 3 != 3 and first & 0x110 != 0x100
              and first & 15 != 15):  # LDR/STR(B/H/SB/SH).W
            rn, rt, load = first & 15, second >> 12, first >> 4 & 1
            if first & 0x80:
                access(rn, second & 0xfff, at, not load, True, False)
            elif second & 0x800:
                offset = second & 0xff
                access(rn, offset if second >> 9 & 1 else -offset, at, not load, second >> 10 & 1, second >> 8 & 1)
            if load:
                forget(rt)
        elif first & 0xfff0 == 0xe840:  # STREX rd, rt, [rn, #imm]
            if first & 15 in known:
                rows.append((known[first & 15], at, True))
            forget(rd)
        elif first & 0xfff0 == 0xe850:  # LDREX
            forget(second >> 12)
        elif first & 0xffe0 == 0xe8c0 and second & 0xf0 in (0x40, 0x50, 0x70):  # STREX/LDREX B, H, D
            if first & 0x10:
                forget(second >> 12, rd)
            else:
                if first & 15 in known:
                    rows.append((known[first & 15], at, True))
                forget(second & 15)
        elif first & 0xfe40 == 0xe840 and (first >> 8 & 1 or first >> 5 & 1):  # LDRD/STRD
            offset, load = (second & 0xff) * 4, first >> 4 & 1
            access(first & 15, offset if first >> 7 & 1 else -offset, at, not load, first >> 8 & 1, first >> 5 & 1)
            if load:
                forget(second >> 12, rd)
        elif first & 0xfe40 == 0xe800 and first >> 7 & 3 in (1, 2):  # LDM/STM (PUSH/POP.W)
            rn, load = first & 15, first >> 4 & 1
            if rn in known:
                rows.append((known[rn], at, not load))
            if load:
                forget(*(register for register in range(16) if second >> register & 1))
            if first >> 5 & 1:
                forget(rn)
        elif ins.target is not None:  # B.W, B<c>.W, BL, BLX
            if ins.call or not ins.conditional:
                call(ins)
        elif first & 0xef10 == 0xee10 and second & 0x10:  # MRC, VMOV to a core register
            forget(second >> 12)
        elif first & 0xee00 == 0xea00 or first & 0xf800 == 0xf000 and not second & 0x8000 or first & 0xff00 in (0xfa00, 0xfb00):
            forget(rd, second >> 12)  # data processing, multiply: rd (and a long multiply's low half)

    for ins in items:
        if ins.at in targets:
            known.clear()
        if ins.thumb:
            (thumb16 if ins.size == 2 else thumb32)(ins)
            continue
        at, word = ins.at, ins.word
        if word >> 28 == 15:
            if ins.call:
                call(ins)
            continue
        rd, rn = word >> 12 & 15, word >> 16 & 15
        pre, up, writeback, load = word >> 24 & 1, word >> 23 & 1, word >> 21 & 1, word >> 20 & 1
        if word == ARM_ENTRY:
            continue
        if word & 0x0f7f0000 == 0x051f0000:  # LDR rd, [pc, #imm]
            offset = word & 0xfff
            literal(rd, at, at + 8 + (offset if up else -offset))
        elif word & 0x0ff00000 == 0x03000000:  # MOVW
            known[rd] = word >> 4 & 0xf000 | word & 0xfff
        elif word & 0x0ff00000 == 0x03400000:  # MOVT
            if rd in known:
                known[rd] = known[rd] & 0xffff | (word >> 4 & 0xf000 | word & 0xfff) << 16
                rows.append((known[rd], at, False))
        elif word & 0x0fef0ff0 == 0x01a00000:  # MOV rd, rm
            if word & 15 in known:
                known[rd] = known[word & 15]
            else:
                forget(rd)
        elif word & 0x0fe00000 in (0x02800000, 0x02400000):  # ADD/SUB rd, rn, #imm
            if rn in known and rn != 15:
                step = _immediate(word)
                known[rd] = (known[rn] + (step if word & 0x0fe00000 == 0x02800000 else -step)) & 0xffffffff
                rows.append((known[rd], at, False))
            else:
                forget(rd)
        elif word & 0x0e000000 == 0x04000000:  # LDR/STR(B) rd, [rn, #imm]
            offset = word & 0xfff
            access(rn, offset if up else -offset, at, not load, pre, writeback)
            if load:
                forget(rd)
        elif word & 0x0e000010 == 0x06000000:  # LDR/STR(B) rd, [rn, rm]
            if not pre or writeback:
                forget(rn)
            if load:
                forget(rd)
        elif word & 0x0e000090 == 0x00000090 and word & 0x60:  # LDRH/STRH/LDRD/STRD/LDRS[BH]
            shape = word >> 5 & 3
            store = not load and shape in (1, 3)
            if word >> 22 & 1:  # immediate offset
                offset = word >> 4 & 0xf0 | word & 15
                access(rn, offset if up else -offset, at, store, pre, writeback)
            elif not pre or writeback:
                forget(rn)
            if load:
                forget(rd)
            elif shape == 2:  # LDRD
                forget(rd, rd + 1)
        elif word & 0x0e000000 == 0x08000000:  # LDM/STM rn, {...}
            if rn in known:
                rows.append((known[rn], at, not load))
            if load:
                forget(*(register for register in range(16) if word >> register & 1))
            if writeback:
                forget(rn)
        elif word & 0x0ff00ff0 == 0x01800f90:  # STREX rd, rt, [rn]
            if rn in known:
                rows.append((known[rn], at, True))
            forget(rd)
        elif word & 0x0ff000f0 == 0x01900090:  # LDREX rd, [rn]
            forget(rd)
        elif word & 0x0f000000 == 0x0a000000:  # B: a tail call passes the registers it holds
            if arguments is not None:
                arguments[at] = known.get(0)
        elif word & 0x0f000000 == 0x0b000000 or word & 0x0ffffff0 == 0x012fff30:  # BL, BLX rm
            if arguments is not None:
                arguments[at] = known.get(0)
            forget(0, 1, 2, 3, 12, 14)
        elif word & 0x0f0000f0 == 0x00000090:  # MUL/MLA write bits 19-16
            forget(rn, rd)
        elif word & 0x0c000000 == 0 and word & 0x01900000 != 0x01100000:  # data processing writes rd
            forget(rd)
    return rows


class Image:
    """The linked mods: code, functions, data objects and the cached writable ranges."""

    def __init__(self, elf_bytes):
        from elftools.elf.elffile import ELFFile
        self.elf = elf = ELFFile(io.BytesIO(elf_bytes))
        self.loaded = [(s['sh_addr'], s.data()) for s in elf.iter_sections()
                       if s['sh_type'] == 'SHT_PROGBITS' and s['sh_flags'] & 2 and s['sh_size']]
        self.code_ranges = [(base, data) for base, data in self.loaded
                     if any(s['sh_addr'] == base and s['sh_flags'] & 4 for s in elf.iter_sections())]
        # Ordinary cached storage: writable, allocated, below the uncached alias.
        self.cached = sorted((s['sh_addr'], s['sh_addr'] + s['sh_size']) for s in elf.iter_sections()
                             if s['sh_flags'] & 3 == 3 and s['sh_size'] and s['sh_addr'] < UNCACHED)
        self.functions, self.symbols, objects, marks, boundaries, unsized = {}, {}, [], [], set(), []
        self.absent = set()  # functions named only by weak references: the image does not link them
        self.thumb = set()
        for symbol in elf.get_section_by_name('.symtab').iter_symbols():
            kind, value, size = symbol['st_info']['type'], symbol['st_value'], symbol['st_size']
            if symbol['st_shndx'] == 'SHN_UNDEF' and symbol['st_info']['bind'] == 'STB_WEAK':
                self.absent.add(symbol.name)
            if kind == 'STT_FUNC' and value & 1:
                self.thumb.add(value & ~1)
            if kind == 'STT_FUNC' and size:
                self.functions[value & ~1] = symbol.name, size
            elif kind == 'STT_FUNC' and symbol['st_shndx'] != 'SHN_UNDEF':
                unsized.append((value & ~1, symbol.name))
            elif kind == 'STT_OBJECT' and size and self.in_cached(value):
                objects.append((value, size, symbol.name))
            elif symbol.name[:2] in ('$a', '$d', '$t'):
                marks.append((value, symbol.name[1]))
            if symbol.name.startswith(EVENT_START) or symbol.name.startswith('__stop_fm_ev_'):
                self.symbols[symbol.name] = value
            if symbol.name.startswith('__x70mod_') and kind == 'STT_NOTYPE':
                boundaries.add(value)
        # Assembly helpers without a .size (the compiler runtime's __aeabi_uldivmod) end where the next function
        # starts, so their relocations are read too.
        starts = sorted(set(self.functions) | {address for address, _ in unsized})
        for address, name in unsized:
            if address not in self.functions:
                index = bisect_right(starts, address)
                end = starts[index] if index < len(starts) else address + 4
                self.functions[address] = name, end - address
        # A region bound (maintenance ranges) is not a reference to the object that happens to start there.
        self.boundaries = frozenset(boundaries)
        self.objects = sorted(set(objects))
        self.object_starts = [address for address, _, _ in self.objects]
        marks.sort()
        self.marks, self.mark_starts = marks, [address for address, _ in marks]
        self.relocations = relocations(elf)
        self.relocation_starts = [row[0] for row in self.relocations]
        self.sections = [(s['sh_addr'], s['sh_addr'] + s['sh_size'], s['sh_flags']) for s in elf.iter_sections()
                         if s['sh_flags'] & 2 and s['sh_size']]
        named = {symbol.name: symbol['st_value'] for symbol in elf.get_section_by_name('.symtab').iter_symbols()
                 if symbol.name.startswith(('__x70mod_lines_', '__start_', '__stop_'))}
        self.named = named
        self.lines = sorted((named[name], named['__x70mod_lines_end' + name[len(LINES_START):]])
                            for name in named if name.startswith(LINES_START)
                            and '__x70mod_lines_end' + name[len(LINES_START):] in named)
        self.read_only = sorted((value, size, symbol.name) for symbol in elf.get_section_by_name('.symtab').iter_symbols()
                                if symbol['st_info']['type'] == 'STT_OBJECT'
                                and (size := symbol['st_size']) and (value := symbol['st_value'])
                                and self.flags(value) is not None and not self.flags(value) & 1)
        self.read_only_starts = [row[0] for row in self.read_only]
        self.events = {}
        for name, start in self.symbols.items():
            if name.startswith(EVENT_START):
                event = name[len(EVENT_START):]
                stop = self.symbols.get('__stop_fm_ev_' + event, start)
                if stop > start:
                    self.events[start] = event, start, stop

    def in_cached(self, address):
        return any(low <= address < high for low, high in self.cached)

    def flags(self, address):
        """The allocated section's flags at an address (1 writable, 4 executable), or None outside the image."""
        return next((flags for low, high, flags in self.sections if low <= address < high), None)

    def in_lines(self, address):
        """Inside an FM_CROSS_CORE group (decomp/tools/mod.py, lines_group)."""
        return any(low <= address < high for low, high in self.lines)

    def relocated(self, low, high):
        """Relocations whose place is in [low, high), in address order."""
        index = bisect_left(self.relocation_starts, low)
        while index < len(self.relocations) and self.relocations[index][0] < high:
            yield self.relocations[index]
            index += 1

    def targets(self, low, high):
        """(place, target, call, symbol) for every relocation in [low, high), the target read from the linked word.
        ValueError names a relocation type the check cannot read: the check never skips one."""
        low_half = {}
        for at, kind, symbol in self.relocated(low, high):
            word = self.word(at)
            if kind in (CALL, JUMP24, PC24):
                yield at, branch_target(at, word), True, symbol
            elif kind in THUMB_BRANCHES:
                size = 2 if kind in (THM_JUMP6, THM_JUMP11, THM_JUMP8) else 4
                linked = word & 0xffff if size == 2 else (word & 0xffff) << 16 | word >> 16
                jump = thumb_branch(at, linked, size)
                if jump is None and linked in (0xf3af8000, 0xbf00):
                    continue  # a call to an undefined weak function, which the linker made a NOP
                if jump is None:
                    raise ValueError(f'Thumb branch relocation at 0x{at:08x} ({symbol}) is not a branch')
                yield at, jump[0], True, symbol
            elif kind in (THM_MOVW, THM_MOVT):
                first, second = word & 0xffff, word >> 16
                if kind == THM_MOVW:
                    low_half[second >> 8 & 15] = thumb_wide_immediate(first, second)
                else:
                    yield (at, thumb_wide_immediate(first, second) << 16 | low_half.pop(second >> 8 & 15, 0), False,
                           symbol)
            elif kind == ABS32:
                yield at, word, False, symbol
            elif kind == MOVW:
                low_half[word >> 12 & 15] = movw_immediate(word)
            elif kind == MOVT:
                yield at, movw_immediate(word) << 16 | low_half.pop(word >> 12 & 15, 0), False, symbol
            elif kind == REL32:
                yield at, (word + at) & 0xffffffff, False, symbol
            elif kind not in (NONE, V4BX, PREL31):
                raise ValueError(f'relocation type {kind} at 0x{at:08x} ({symbol}) is not one the core-1 check reads')

    def read_only_extent(self, address, symbol):
        """The read-only bytes a reference to `address` names: a __start_X .. __stop_X range, or the object holding it."""
        if symbol.startswith('__start_') and '__stop_' + symbol[8:] in self.named:
            return address, self.named['__stop_' + symbol[8:]]
        # An end bound names its own range, not the next range's first record, which has the same address.
        if symbol.startswith('__stop_') and '__start_' + symbol[7:] in self.named:
            return self.named['__start_' + symbol[7:]], address
        index = bisect_right(self.read_only_starts, address) - 1
        if index >= 0 and address < self.read_only[index][0] + self.read_only[index][1]:
            start, size, _ = self.read_only[index]
            return start, start + size
        return None

    def word(self, address):
        for base, data in self.loaded:
            if base <= address and address + 4 <= base + len(data):
                return struct.unpack_from('<I', data, address - base)[0]
        return None

    def code(self, address, size):
        """The instructions of one function, without its literal pools, in the instruction set its mapping symbols
        ($a, $t, $d) give; where none inside the function does, the function symbol's own (bit 0). An
        `ldr pc, [pc, #-4]` (an ARM entry or a linker veneer) is a jump to the word after it, and a Thumb `bx pc` (a
        veneer) continues as A32 at the next word."""
        for base, data in self.code_ranges:
            if base <= address and address + size <= base + len(data):
                break
        else:
            raise ValueError(f'core 1 code at 0x{address:08x} is not in the linked sections')
        end = address + size
        index = bisect_left(self.mark_starts, address)
        marks = [mark for mark in self.marks[index:bisect_left(self.mark_starts, end)]]
        mode = 't' if address in self.thumb else 'a'
        at, block, found = address, 0, []
        while at < end:
            while marks and marks[0][0] <= at:
                mode = marks.pop(0)[1]
                block = 0
            if mode == 'd':
                at = marks[0][0] if marks else end
                continue
            if mode == 'a':
                if at + 4 > end:
                    break
                (word,) = struct.unpack_from('<I', data, at - base)
                if word == ARM_ENTRY:
                    literal = self.word(at + 4)
                    found.append(Instruction(at, word, 4, False, False,
                                             None if literal is None else literal & ~1, False))
                    at += 8
                    continue
                target = branch_target(at, word) if word >> 25 & 7 == 5 else None
                call = target is not None and (word >> 28 == 15 or bool(word >> 24 & 1))
                found.append(Instruction(at, word, 4, False, word >> 28 not in (14, 15), target, call))
                at += 4
                continue
            if at + 2 > end:
                break
            (half,) = struct.unpack_from('<H', data, at - base)
            if half >> 11 in (0b11101, 0b11110, 0b11111) and at + 4 <= end:
                (second,) = struct.unpack_from('<H', data, at + 2 - base)
                word, size_ = half << 16 | second, 4
            else:
                word, size_ = half, 2
            conditional = block > 0
            block = max(block - 1, 0)
            jump = thumb_branch(at, word, size_)
            target, call = (jump[0] & ~1, jump[1]) if jump else (None, False)
            conditional = conditional or bool(jump and jump[2])
            found.append(Instruction(at, word, size_, True, conditional, target, call))
            if size_ == 2 and word & 0xff00 == 0xbf00 and word & 15:  # IT: up to four conditional instructions
                block = 4 - (word & -word).bit_length() + 1
            if size_ == 2 and word == 0x4778:  # bx pc: A32 from the next word
                mode, at = 'a', (at + 4) & ~3
                continue
            at += size_
        return found

    def resolve(self, address):
        """The function an address enters: an ARM entry's or a linker veneer's target (stock is handed the ARM entry
        of a Thumb function, decomp/tools/mod_thumb.py), else the address itself."""
        for _ in range(4):
            word = self.word(address)
            if word == ARM_ENTRY:
                literal = self.word(address + 4)
                if literal is None:
                    break
                address = literal & ~1
                continue
            if address in self.thumb and word is not None and word & 0xffff == 0x4778:  # bx pc; nop; A32 jump
                arm = (address + 4) & ~3
                following = self.word(arm)
                if following == ARM_ENTRY:
                    address = arm
                    continue
                target = branch(arm, following) if following is not None else None
                if target is None:
                    break
                address = target
                continue
            break
        return address

    def object_at(self, address):
        index = bisect_right(self.object_starts, address) - 1
        if index >= 0:
            start, size, name = self.objects[index]
            if address < start + size:
                return start, size, name
        return None

    def line_neighbors(self, start, size):
        """Other objects in the cache lines [start, start + size) touches."""
        low, high = start & ~(LINE - 1), (start + max(size, 1) + LINE - 1) & ~(LINE - 1)
        index = bisect_right(self.object_starts, low) - 1
        found = []
        for other in self.objects[max(index, 0):]:
            if other[0] >= high:
                break
            if other[0] + other[1] > low and (other[0], other[1]) != (start, size) and other[2] not in found:
                found.append(other[2])
        return found


DISPATCH_SECTION = '.x70mod.core1_dispatch'
STILL_RECORD_BYTES, STAGE_BYTES, ORDERED, SEQUENTIAL = 8, 20, 2, 3  # fm_still_exr2.h pins the layout


def records(image, section):
    found = image.elf.get_section_by_name(section)
    return ([image.resolve(address & ~1) for address, in struct.iter_unpack('<I', found.data())]
            if found is not None else [])


FIELD_SECTION = '.x70mod.core1_dispatch_field'
CPU0_ONLY_SECTION = '.x70mod.cpu0_only'


def field_dispatchers(image):
    """{dispatcher: [(target, label)]} from FM_CORE1_DISPATCH_FIELD records (fm_mod_declarations.h: dispatcher,
    field offset, stride, then the record section's name, NUL-terminated, each record 4-byte aligned): the field of
    the read-only object every word record of that section names."""
    section = image.elf.get_section_by_name(FIELD_SECTION)
    data, found, at = (section.data() if section else b''), {}, 0
    while at + 12 <= len(data):
        dispatcher, offset, stride = struct.unpack_from('<III', data, at)
        end = data.index(b'\0', at + 12)
        name = data[at + 12:end].decode()
        at = (end + 4) & ~3
        table = image.elf.get_section_by_name(name)
        rows = found.setdefault(dispatcher & ~1, [])
        if not stride or stride % 4:
            raise ValueError(f'FM_CORE1_DISPATCH_FIELD record for {name!r} has no whole-word stride')
        # An image that links no record of the section has no object to call through.
        words = table.data() if table is not None else b''
        for place in range(0, len(words) - 3, stride):
            (address,) = struct.unpack_from('<I', words, place)
            flags = image.flags(address)
            if flags is None or flags & 1:
                raise ValueError(f'{name} record at offset {place} names 0x{address:08x}, which is not read-only '
                                 'data: a core-1 dispatch field must be fixed at link time')
            target = image.word(address + offset)
            if target:
                rows.append((image.resolve(target & ~1), f'{name} record'))
    return found


def cpu0_only(image):
    """({function}, [why]) for FM_CPU0_ONLY records: core 1's closure stops at these functions, so each must call
    FM_Tasks_core (FM_CPU0_ONLY_GUARD, lib/tasks) before any other call or branch out of itself, and on an image
    with core-1 code that function, or the provider function it calls, must read EXR II's core identity (DBGDSAR)."""
    functions, problems = {image.resolve(address) for address in records(image, CPU0_ONLY_SECTION)}, []
    indexes = {address for address, (name, _) in image.functions.items() if name == CORE_INDEX}
    for address in sorted(functions):
        if address not in image.functions:
            problems.append(f'FM_CPU0_ONLY record 0x{address:08x} is not a linked function')
            continue
        name, size = image.functions[address]
        guarded = False
        for ins in image.code(address, size):
            target = None if ins.target is None else image.resolve(ins.target)
            if ins.call and target in indexes:
                guarded = True
                break
            if instruction_indirect(ins) or target is not None and not address <= target < address + size:
                break
        if not guarded:
            problems.append(f'FM_CPU0_ONLY({name}) does not call {CORE_INDEX} before its first call; '
                            'begin it with FM_CPU0_ONLY_GUARD')
    for address in indexes if functions else ():
        name, size = image.functions[address]
        code = image.code(address, size)
        callees = {target for ins in code if ins.target is not None
                   and (target := image.resolve(ins.target)) in image.functions}
        if not any(reads_core_identity(ins) for function in {address} | callees
                   for ins in image.code(function, image.functions[function][1])):
            problems.append(f'{CORE_INDEX} does not read the core identity register (DBGDSAR) that tells EXR II\'s '
                            'cores apart')
    return functions, problems


CALLBACK_SECTION = '.x70mod.core1_callback'
DROP = 'FM_Core1Caches_drop'
FINISH = 'FM_CoreJobs_finish'


def stores(word):
    """The base register of an A32 store, or None: STR(B/H/D), STM, STREX."""
    if word >> 28 == 15:
        return None
    if word & 0x0c100000 == 0x04000000 or word & 0x0e100000 == 0x08000000:  # STR(B), STM
        return word >> 16 & 15
    if word & 0x0ff00ff0 == 0x01800f90:  # STREX
        return word >> 16 & 15
    if word & 0x0e100090 == 0x00000090 and word >> 5 & 3 in (1, 3):  # STRH, STRD
        return word >> 16 & 15
    return None


def hand_backs(image):
    """Why not, for each claimed job (a function that calls FM_Core1Caches_drop) whose FM_CoreJobs_finish does not
    follow a drop directly, and for each function such a job calls that finishes for it: after done, CPU0
    releases or reuses the job's memory, and a line core 1 left dirty would land in it later (decomp/mods/
    CROSS_CORE.md, the handoff table)."""
    drops = {address for address, (name, _) in image.functions.items() if name == DROP}
    finishes = {address for address, (name, _) in image.functions.items() if name == FINISH}
    if not drops or not finishes:
        return []
    bodies = {}
    for address, (name, size) in image.functions.items():
        try:
            bodies[address] = image.code(address, size)
        except ValueError:
            continue

    def target(ins):
        return None if ins.target is None else image.resolve(ins.target)

    called = {address: {target(ins) for ins in code} - {None} for address, code in bodies.items()}
    problems = []
    for address, code in bodies.items():
        if not called[address] & finishes or not called[address] & drops:
            continue
        name = image.functions[address][0]
        entered = {ins.target for ins in code}
        for index, ins in enumerate(code):
            if target(ins) not in finishes:
                continue
            why = 'no FM_Core1Caches_drop before it'
            for back in range(index - 1, -1, -1):
                previous = code[back]
                if code[back + 1].at in entered:
                    why = f'a branch enters at 0x{code[back + 1].at:08x}, after the drop'
                    break
                if previous.target is not None:
                    why = None if target(previous) in drops and previous.call else why
                    break
                base = instruction_stores(previous)
                if base is not None and base != 13:
                    why = f'it stores at 0x{previous.at:08x} after the drop'
                    break
            if why:
                problems.append(f'{name} finishes at 0x{ins.at:08x} with {why}')
    for address, code in bodies.items():
        if called[address] & finishes and not called[address] & drops:
            for caller, targets in called.items():
                if address in targets and targets & drops:
                    problems.append(f'{image.functions[caller][0]} finishes through '
                                    f'{image.functions[address][0]}, which does not drop first')
    return sorted(set(problems))


def callbacks(image):
    """[(function, job name)] from FM_CORE1_CALLBACK records (function, then the job's name, NUL-terminated, each
    record 4-byte aligned): a function a claimed job calls through a pointer."""
    section = image.elf.get_section_by_name(CALLBACK_SECTION)
    data, found, at = (section.data() if section else b''), [], 0
    while at + 4 <= len(data):
        (function,) = struct.unpack_from('<I', data, at)
        end = data.index(b'\0', at + 4)
        found.append((image.resolve(function & ~1), data[at + 4:end].decode()))
        at = (end + 4) & ~3
    return found


def claimed_roots(image):
    """({root: label} that run after core 1's claim dropped its cache, [why not] for each callback record that names a
    job that does not): a still stage (its runner claims), a recorded function that calls FM_Core1Caches_drop itself,
    and an FM_CORE1_CALLBACK whose job is one of those."""
    drops = {address for address, (name, _) in image.functions.items() if name == DROP}
    claimed = {address: label for address, label in stage_roots(image)}
    for address in records(image, SECTION):
        if address in image.functions:
            name, size = image.functions[address]
            if any(ins.target is not None and image.resolve(ins.target) in drops
                   for ins in image.code(address, size)):
                claimed[address] = name
    problems = []
    names = {}
    for address, label in claimed.items():
        names.setdefault(image.functions.get(address, (label, 0))[0], address)
    for function, job in callbacks(image):
        name = image.functions.get(function, (f'0x{function:08x}', 0))[0]
        if job in names:
            claimed[function] = f'{job} callback'
        elif not any(linked == job for linked, _ in image.functions.values()):
            continue  # a job this image does not link runs nothing here; the callback stays unclaimed
        else:
            problems.append(f'FM_CORE1_CALLBACK({name}, {job}): {job} is not a still stage and does not call {DROP}')
    return claimed, problems


def stage_roots(image):
    """(run function, label) of every still stage core 1 may run, read from the linked EXR II pass records:
    __start_fm_still_pass -> binding -> FM_StillPass -> stages -> run. Row-local and band stages run in core-1
    bands, and a sequential stage with a margin in split walks; ordered stages and unsplit sequential ones run on
    CPU0."""
    start, stop = image.named.get('__start_fm_still_pass'), image.named.get('__stop_fm_still_pass')
    roots = []
    for entry in range(start or 0, stop or 0, STILL_RECORD_BYTES):
        binding = image.word(entry)
        still = image.word(binding) if binding else None
        if not still:
            continue
        stages, count = image.word(still + 20), image.word(still + 24) & 0xffff
        owner = next((name for start_, size, name in image.read_only if start_ <= still < start_ + size),
                     f'0x{still:08x}')
        for stage in range(stages, stages + count * STAGE_BYTES, STAGE_BYTES):
            kind, margin, run = image.word(stage), image.word(stage + 4), image.word(stage + 12)
            if run and kind != ORDERED and (kind != SEQUENTIAL or margin):
                roots.append((image.resolve(run & ~1), f'{owner} stage'))
    return roots


def reach(image, roots=None):
    """Every function core 1 runs and every address its code and the read-only data it follows names, exactly from
    the linked image's relocations (the mods link with --emit-relocs), in A32 and Thumb code alike:

    - roots: FM_CORE1_CODE records and the still stages core 1 runs (stage_roots);
    - a direct call or branch (R_ARM_CALL, R_ARM_JUMP24, their Thumb forms, or one the assembler resolved in its
      section) is followed, through an ARM entry or a linker veneer (Image.resolve) to the function it enters;
    - a reference to read-only data is followed through that data's own relocations (an event's subscriber range
      __start_fm_ev_X .. __stop_fm_ev_X, a table object), and a function a followed table names is core-1 code: the
      code reads the table to call it;
    - a function address formed in code is not followed: a call through a pointer needs its own FM_CORE1_CODE record,
      and a function that calls through a pointer must be declared FM_CORE1_DISPATCH.

    roots, when given, are the (function, path) to start from instead.

    Returns (entries, {function: path}, [(target, symbol, path, place)] for every writable target,
    [(function, place)] indirect calls)."""
    entries = records(image, SECTION) + [function for function, _ in callbacks(image)]
    fields = field_dispatchers(image)
    stops, _ = cpu0_only(image)
    if roots is not None:
        todo = list(roots)
    else:
        todo = [(address, ()) for address in dict.fromkeys(entries)]
        todo += [(address, (label,)) for address, label in stage_roots(image)]
    seen, reached, references, calls, followed = set(), {}, [], [], set()
    while todo:
        address, path = todo.pop()
        address = image.resolve(address)
        if address in seen or address in stops:
            continue
        seen.add(address)
        if address not in image.functions:
            if image.flags(address) is None and path:  # stock code, which core 1 runs today
                continue
            raise ValueError(f'core 1 function record 0x{address:08x} is not a linked function')
        name, size = image.functions[address]
        path += name,
        reached[address] = path
        todo += [(target, path + (label,)) for target, label in fields.get(address, ())]
        code = image.code(address, size)
        calls += [(address, ins.at) for ins in code if instruction_indirect(ins)]
        # The assembler resolves a branch within one section without a relocation (assembly, or C built without
        # -ffunction-sections), so direct branches out of the function are decoded as well.
        todo += [(target, path) for ins in code if ins.target is not None
                 and not address <= ins.target < address + size
                 and (target := image.resolve(ins.target)) in image.functions]
        work = [(address, address + size, True)]
        while work:
            low, high, code_ = work.pop()
            for at, target, call, symbol in image.targets(low, high):
                flags = image.flags(target)
                if flags is None:
                    continue  # stock memory: stock's own protocol
                if flags & 4:
                    if call or not code_:
                        todo.append((target & ~1, path))
                    continue
                if not flags & 1:
                    extent = image.read_only_extent(target, symbol)
                    if extent and extent not in followed:
                        followed.add(extent)
                        work.append((*extent, False))
                    continue
                references.append((target, symbol, path, at))
    return entries, reached, references, calls


def core1_functions(elf_bytes):
    """address -> whether core 1's checked code includes the linked function there: a recorded function, a still stage
    core 1 runs, or one those reach (reach). decomp/tools/mod_core1_sites.py asks it of every hook's handler."""
    image = Image(elf_bytes)
    _, reached, _, _ = reach(image)

    def included(address):
        return image.resolve(address & ~1) in reached
    return included


STORAGE_SECTION = '.x70mod.core1_storage'
INPUT, OUTPUT, PRIVATE = 1, 2, 3
KINDS = {INPUT: 'FM_CORE1_INPUT', OUTPUT: 'FM_CORE1_OUTPUT', PRIVATE: 'FM_CORE1_PRIVATE'}
# An input is cleaned by a range that holds it, or by FM_Core1Caches_drop on CPU0, which cleans all of FujiMod's
# own memory by line (lib/core1-caches); EXR II has no whole-cache walk (lib/caches README).
TRANSFER, WALK = 'FM_Caches_transfer', DROP
RANGES = {TRANSFER, 'FM_Caches_transferEnclosing'}


def declarations(image):
    """FM_CORE1_INPUT/OUTPUT/PRIVATE records (fm_mod_declarations.h, FM_CORE1_STORAGE_NAMED: storage, how and the
    maintenance function's name, NUL-terminated, each record 4-byte aligned):
    {object: [(how, maintenance name), ...]}; ValueError for a record that names no cached object."""
    section = image.elf.get_section_by_name(STORAGE_SECTION)
    data, found, at = (section.data() if section else b''), {}, 0
    while at + 8 <= len(data):
        storage, how = struct.unpack_from('<II', data, at)
        end = data.index(b'\0', at + 8)
        maintenance = data[at + 8:end].decode()
        at = (end + 4) & ~3
        target = image.object_at(storage) if image.in_cached(storage) else None
        if target is None or how not in KINDS:
            raise ValueError(f'core 1 storage record 0x{storage:08x} names no ordinary cached object; '
                             'X70_SHARED storage needs no declaration (decomp/mods/CROSS_CORE.md)')
        found.setdefault(target, []).append((how, maintenance))
    return found


def calls(image, address):
    """Names of the functions one function branches to directly."""
    name, size = image.functions[address]
    return {image.functions[target][0] for ins in image.code(address, size)
            if ins.target is not None and (target := image.resolve(ins.target)) in image.functions}


def references(image, address, start, size):
    """Whether one function forms an address inside [start, start + size)."""
    name, length = image.functions[address]
    return any(start <= value < start + max(size, 1)
               for value, _, _ in accesses(image.code(address, length), image.word))


def transfers(image, address, start, size):
    """Whether one function passes an address inside [start, start + size) as the storage of a range transfer."""
    name, length = image.functions[address]
    code, arguments = image.code(address, length), {}
    accesses(code, image.word, arguments)
    for ins in code:
        target = None if ins.target is None else image.resolve(ins.target)
        value = arguments.get(ins.at)
        if (target in image.functions and image.functions[target][0] in RANGES and value is not None
                and start <= value < start + max(size, 1)):
            return True
    return False


def exits(word):
    """Whether an A32 instruction leaves its function other than by a direct branch: a return, or a write to pc
    the walk cannot follow (a jump table, a call through a register), which counts as an exit it cannot see."""
    if word & 0x0ffffff0 == 0x012fff10:  # BX rm
        return True
    if word & 0x0e108000 == 0x08108000:  # LDM with pc
        return True
    if word & 0x0c10f000 == 0x0410f000:  # LDR pc
        return True
    return word & 0x0c00f000 == 0x0000f000 and word & 0x01900000 != 0x01100000  # data processing into pc


def walks_on_every_path(image, address):
    """Whether every path through one function, from its entry to each exit, calls FM_Core1Caches_drop: a drop on
    one path does not clean an input that another path hands core 1."""
    name, length = image.functions[address]
    code = {ins.at: ins for ins in image.code(address, length)}
    end = address + length

    def walk(target):
        target = image.resolve(target)
        return target in image.functions and image.functions[target][0] == WALK

    seen, pending = set(), [address]
    while pending:
        at = pending.pop()
        if at in seen or at not in code:
            continue
        seen.add(at)
        ins = code[at]
        if ins.target is not None and ins.call and walk(ins.target):  # BL to the walk: this path walks
            continue
        if ins.target is not None and not ins.call:
            if walk(ins.target):  # a tail call to the walk
                if not ins.conditional:
                    continue
            elif address <= ins.target < end:
                pending.append(ins.target)
            else:
                return False  # a tail call elsewhere leaves without walking
            if not ins.conditional:
                continue
        elif instruction_exits(ins):
            return False
        pending.append(at + ins.size)
    return True


def maintained(image, target, how, maintenance, reached):
    """None when a function of the declared name cleans the object on the right core, else why not."""
    start, size, name = target
    candidates = [address for address, (function, _) in image.functions.items() if function == maintenance]
    if not candidates:
        return f'{KINDS[how]}({name}, {maintenance}) names no linked function'
    reasons = []
    for address in candidates:
        on_core1 = address in reached
        called = calls(image, address)
        if how == INPUT and on_core1:
            reasons.append(f'{maintenance} runs on core 1; CPU0 cleans an input')
        elif how == OUTPUT and not on_core1:
            reasons.append(f'{maintenance} is not core-1 code; core 1 cleans its output')
        elif RANGES & called and transfers(image, address, start, size):
            return None
        elif how == INPUT and WALK in called and walks_on_every_path(image, address):
            return None
        elif how == INPUT and WALK in called:
            reasons.append(f'{maintenance} drops on some paths only, and no range it maintains includes {name}: '
                           f'clean {name} by line where it is written')
        else:
            reasons.append(f'{maintenance} does not call {TRANSFER} on {name}' + (f' or {WALK}' if how == INPUT else ''))

    return f'{KINDS[how]}({name}, {maintenance}): ' + '; '.join(dict.fromkeys(reasons))


def physical_overlaps(image):
    """Uncached sections whose 32-byte lines (at their cached address) also hold cached storage: a cached copy of
    such a line, written back, overwrites the uncached words."""
    sections = [(s.name, s['sh_addr'], s['sh_size']) for s in image.elf.iter_sections()
                if s['sh_flags'] & 2 and s['sh_size']]
    cached = [(name, address, size) for name, address, size in sections if address < UNCACHED]
    found = []
    for name, address, size in sections:
        if address < UNCACHED:
            continue
        low = (address & ~UNCACHED) & ~(LINE - 1)
        high = ((address & ~UNCACHED) + size + LINE - 1) & ~(LINE - 1)
        for other, start, length in cached:
            if start < high and low < start + length:
                found.append(f'{name} (0x{address:08x}, {size} bytes) shares a cache line with {other} '
                             f'(0x{start:08x}, {length} bytes)')
    return found


def line_groups(image):
    """FM_CROSS_CORE groups that do not own whole lines: a bound off a line, or an object in a group that does not
    start one (decomp/tools/mod.py, lines_group)."""
    found = []
    for low, high in image.lines:
        if low != high and (low % LINE or high % LINE):  # an empty group holds nothing
            found.append(f'FM_CROSS_CORE group 0x{low:08x}..0x{high:08x} is not on whole cache lines')
        for start, size, name in image.objects:
            if low <= start < high and start % LINE:
                found.append(f'FM_CROSS_CORE object {name} (0x{start:08x}) does not start a cache line')
    return found


def check(elf_bytes):
    """Names of the recorded functions; ValueError names every rule core-1 code breaks
    (decomp/mods/CROSS_CORE.md) and how core 1 gets there:

    - floating point;
    - a reference, by any relocation of the code core 1 runs or of the read-only data it follows, to writable cached
      storage that is not FM_CROSS_CORE (X70_SHARED and read-only data are always allowed);
    - FM_CROSS_CORE storage core 1 reaches without an FM_CORE1_INPUT/OUTPUT/PRIVATE declaration, a core-1 store into
      an input, and a declared maintenance function that does not clean the object on the right core;
    - a call through a pointer in a function not declared FM_CORE1_DISPATCH;
    - FM_CROSS_CORE groups off whole lines, and X70_SHARED storage whose cache lines also hold cached storage
      (checked on every image)."""
    image = Image(elf_bytes)
    problems = []
    overlaps = physical_overlaps(image)
    if overlaps:
        problems.append('uncached storage shares a cache line with cached storage; a write-back of the cached '
                        'line overwrites it (decomp/mods/CROSS_CORE.md, "Placement"): ' + '; '.join(overlaps))
    groups = line_groups(image)
    if groups:
        problems.append('FM_CROSS_CORE storage does not own whole cache lines: ' + '; '.join(groups))
    entries, reached, references, indirect_calls = reach(image)
    if not reached:
        if problems:
            raise ValueError('. '.join(problems))
        return []
    declared = declarations(image)
    dispatchers = set(records(image, DISPATCH_SECTION)) | set(field_dispatchers(image))
    problems += cpu0_only(image)[1]
    hand_back = hand_backs(image)
    if hand_back:
        problems.append('a claimed job publishes done with lines core 1 may have dirtied: finish through '
                        'FM_Core1Caches_finish (fm_core1_hand_back.h): ' + '; '.join(hand_back))
    floating, stores, loads, outside, undispatched = [], {}, {}, {}, []
    for address, path in reached.items():
        name, size = image.functions[address]
        code = image.code(address, size)
        bad = next((ins.at for ins in code if instruction_floating_point(ins)), None)
        if bad is not None:
            floating.append(f'{" > ".join(path)} (0x{bad:08x})')
        for value, at, store in accesses(code, image.word):
            target = image.object_at(value) if image.in_cached(value) and value not in image.boundaries else None
            if target is not None:
                (stores if store else loads).setdefault(target, f'{" > ".join(path)} (0x{at:08x})')
    for function, at in indirect_calls:
        if function not in dispatchers:
            undispatched.append(f'{" > ".join(reached[function])} (0x{at:08x})')
    for target, symbol, path, at in references:
        if target >= UNCACHED or symbol.startswith('__x70mod_') or not image.in_cached(target):
            continue
        found = image.object_at(target)
        how = f'{" > ".join(path)} (0x{at:08x})'
        if found is None:
            outside.setdefault((target, symbol), f'{how} names 0x{target:08x} ({symbol})')
        elif not image.in_lines(found[0]):
            outside.setdefault(found, f'{how} names {found[2]} (0x{found[0]:08x})')
        else:
            loads.setdefault(found, how)
    undeclared, misdeclared = [], []
    for target, how in sorted(stores.items()):
        start, size, name = target
        kinds = {kind for kind, _ in declared.get(target, ())}
        if INPUT in kinds and image.in_lines(start):
            misdeclared.append(f'{how} stores to {name} (0x{start:08x}), an FM_CORE1_INPUT core 1 only reads')
    for target, how in sorted(loads.items()):
        if image.in_lines(target[0]) and target not in declared:
            undeclared.append(f'{how} reaches {target[2]} (0x{target[0]:08x})')
    for target, rows in sorted(declared.items()):
        start, size, name = target
        if not image.in_lines(start):
            misdeclared.append(f'{KINDS[rows[0][0]]}({name}) is not FM_CROSS_CORE storage')
            continue
        if target not in stores and target not in loads:
            continue  # declared for a path this image does not link, or one core 1 reaches through a pointer
        unlinked = []
        for how, maintenance in rows:
            if how != PRIVATE:
                if not any(function == maintenance for function, _ in image.functions.values()):
                    unlinked.append(f'{KINDS[how]}({name}, {maintenance})')
                    continue
                why = maintained(image, target, how, maintenance, reached)
                if why:
                    misdeclared.append(why)
        # A maintenance function this image does not link runs on no path here; one of the object's records must
        # still name a linked function. Inlining removes the name, so a maintenance function stays noinline. A weak
        # reference left undefined proves the image has no such function (a stock chain without lib/still-passes/exr2/workers).
        if (unlinked and len(unlinked) == sum(how != PRIVATE for how, _ in rows)
                and not any(maintenance in image.absent for how, maintenance in rows if how != PRIVATE)):
            misdeclared.append(f'{" and ".join(unlinked)} name no linked function; an inlined one needs noinline')
    # An input is coherent on core 1 only after its claim invalidated core 1's copy: code that runs outside a claimed
    # job (a stock-site hook, a message handler) reads it through whatever line core 1 kept.
    claimed, why = claimed_roots(image)
    misdeclared += why
    inputs = {target for target, rows in declared.items() if any(how == INPUT for how, _ in rows)}
    if inputs:
        unclaimed = [(address, ()) for address in dict.fromkeys(records(image, SECTION)) if address not in claimed]
        _, _, outside_refs, _ = reach(image, unclaimed) if unclaimed else ((), (), [], ())
        early = {}
        for target, symbol, path, at in outside_refs:
            found = image.object_at(target) if image.in_cached(target) else None
            if found in inputs:
                early.setdefault(found, f'{" > ".join(path)} (0x{at:08x}) names {found[2]} (0x{found[0]:08x})')
        if early:
            problems.append('core 1 reads an FM_CORE1_INPUT outside a claimed job, where FM_Core1Caches_drop has not '
                            'invalidated its copy: make it X70_SHARED, or declare the function FM_CORE1_CALLBACK of '
                            'the claimed job that calls it (decomp/mods/CROSS_CORE.md): '
                            + '; '.join(sorted(early.values())))
    if floating:
        problems.append('core 1 has no usable floating-point unit on the camera (lib/core1-job/README.md), but runs: '
                        + '; '.join(sorted(floating)))
    if outside:
        problems.append('core 1 reaches cached storage that is not FM_CROSS_CORE; its cache line can hold another '
                        "agent's words, and one core's write-back overwrites the other's (X19, decomp/mods/"
                        'CROSS_CORE.md). Define it FM_CROSS_CORE with an FM_CORE1_INPUT, FM_CORE1_OUTPUT or '
                        'FM_CORE1_PRIVATE declaration, or X70_SHARED when both cores write it: '
                        + '; '.join(sorted(outside.values())))
    if undispatched:
        problems.append('core 1 calls through a pointer; record each function it can reach with FM_CORE1_CODE (or as '
                        'a still stage), then declare the caller FM_CORE1_DISPATCH (decomp/mods/CROSS_CORE.md): '
                        + '; '.join(sorted(undispatched)))
    if undeclared:
        problems.append('core 1 reaches FM_CROSS_CORE storage nothing declares; declare it FM_CORE1_INPUT, '
                        'FM_CORE1_OUTPUT or FM_CORE1_PRIVATE with its cache maintenance (decomp/mods/CROSS_CORE.md): '
                        + '; '.join(undeclared))
    if misdeclared:
        problems.append('core 1 storage declarations do not hold (decomp/mods/CROSS_CORE.md): '
                        + '; '.join(misdeclared))
    if problems:
        raise ValueError('. '.join(problems))
    return [image.functions[address][0] for address in dict.fromkeys(entries) if address in image.functions]
