"""Check linked XPP mod instructions for statically resolvable flash-window accesses.

The scan resolves common A32 and Thumb constant-building instructions and
PC-relative literal loads within ELF code ranges. A reported address may be a known
high prefix when lower bits or offsets are dynamic. It does not follow register values across
calls or branch joins, infer values from mutable memory, or analyze stock code.
"""
import json
import struct

from capstone import Cs, CS_ARCH_ARM, CS_GRP_JUMP, CS_MODE_ARM, CS_MODE_THUMB
from capstone import arm_const as arm
from elftools.elf.elffile import ELFFile
import pytest

from decomp.tools import mod_ninja_xpp
from tools import firmware_registry as registry

MODS = registry.ROOT / 'decomp/mods'
BACKUP_MODS = (MODS / 'fujimod', MODS / 'internal-data-backup')
# Match the Thumb size policy of the X-T20 release. X100F uses ARM.
REQUEST = mod_ninja_xpp.Request(
    BACKUP_MODS, target='xt20-211', thumb=True, arm_size_policy=True)
X100F_REQUEST = mod_ninja_xpp.Request(BACKUP_MODS, target='x100f-212')
WINDOW = 0xf0000000
MASK = 0xffffffff
CALL_CLOBBERS = (arm.ARM_REG_R0, arm.ARM_REG_R1, arm.ARM_REG_R2, arm.ARM_REG_R3,
                 arm.ARM_REG_R12, arm.ARM_REG_LR)


def program_counter(insn):
    """The value an instruction reads from PC. Thumb literal loads align it to a word."""
    return (insn.address + 4) & ~3 if insn._cs.mode & CS_MODE_THUMB else insn.address + 8


def operand_value(insn, operand, registers):
    if operand.type == arm.ARM_OP_IMM:
        return operand.imm & MASK
    if operand.type != arm.ARM_OP_REG:
        return None
    value = registers.get(operand.reg)
    if operand.reg == arm.ARM_REG_PC:
        value = program_counter(insn)
    if value is None or operand.shift.type not in (arm.ARM_SFT_INVALID, arm.ARM_SFT_LSL):
        return None
    return (value << operand.shift.value) & MASK


def access_address(insn, operand, registers):
    memory = operand.mem
    base = program_counter(insn) if memory.base == arm.ARM_REG_PC else registers.get(memory.base)
    if base is None:
        return None
    index = 0
    if memory.index:
        index = registers.get(memory.index)
        if index is None or operand.shift.type not in (arm.ARM_SFT_INVALID, arm.ARM_SFT_LSL):
            return base if base >= WINDOW else None
        index = (index << operand.shift.value) * memory.scale
        if operand.subtracted:
            index = -index
    return (base + index + memory.disp) & MASK


def tracked_write(insn, registers, memory_addresses, read_literal):
    operands = insn.operands
    if insn.cc != arm.ARM_CC_AL or not operands or operands[0].type != arm.ARM_OP_REG:
        return None
    dest = operands[0].reg
    # Thumb spells the wide-immediate forms separately, and its two-operand forms leave out
    # the first source, which is the destination.
    kind = {arm.ARM_INS_ADDW: arm.ARM_INS_ADD, arm.ARM_INS_SUBW: arm.ARM_INS_SUB}.get(insn.id, insn.id)
    if kind in (arm.ARM_INS_MOV, arm.ARM_INS_MOVW, arm.ARM_INS_MOVT, arm.ARM_INS_MVN):
        value = operand_value(insn, operands[1], registers)
        if value is not None:
            if kind == arm.ARM_INS_MOVT:
                old = registers.get(dest)
                if old is None and value << 16 < WINDOW:
                    return None
                value = (value << 16) | ((old or 0) & 0xffff)
            elif kind == arm.ARM_INS_MVN:
                value = ~value
            return dest, value & MASK
    if kind in (arm.ARM_INS_ADD, arm.ARM_INS_SUB, arm.ARM_INS_ORR):
        left, right = (operand_value(insn, op, registers) for op in operands[-2:])
        if left is not None and right is not None:
            if kind == arm.ARM_INS_ADD:
                return dest, (left + right) & MASK
            if kind == arm.ARM_INS_SUB:
                return dest, (left - right) & MASK
            return dest, (left | right) & MASK
        if left is not None and left >= WINDOW and kind in (arm.ARM_INS_ADD, arm.ARM_INS_SUB, arm.ARM_INS_ORR):
            return dest, left
        if right is not None and right >= WINDOW and kind in (arm.ARM_INS_ADD, arm.ARM_INS_ORR):
            return dest, right
    if (kind == arm.ARM_INS_LDR and operands[1].type == arm.ARM_OP_MEM
            and operands[1].mem.base == arm.ARM_REG_PC and memory_addresses):
        literal = read_literal(memory_addresses[0])
        if literal is not None:
            return dest, literal
    return None


def high_window_accesses(code, start, read_literal, mode=CS_MODE_ARM):
    disassembler = Cs(CS_ARCH_ARM, mode)
    disassembler.detail = True
    instructions = list(disassembler.disasm(code, start))
    assert sum(insn.size for insn in instructions) == len(code), f'incomplete decode at {start:#010x}'
    # The target is the last operand: cbz and cbnz name a register first.
    branch_targets = {insn.operands[-1].imm & MASK for insn in instructions
                      if insn.group(CS_GRP_JUMP) and insn.operands
                      and insn.operands[-1].type == arm.ARM_OP_IMM}
    registers = {}
    for insn in instructions:
        if insn.address in branch_targets:
            registers.clear()
        addresses = [access_address(insn, operand, registers) for operand in insn.operands
                     if operand.type == arm.ARM_OP_MEM]
        if insn.mnemonic.startswith(('ldm', 'stm')):
            addresses.append(operand_value(insn, insn.operands[0], registers))
        for address in addresses:
            if address is not None and address >= WINDOW:
                yield insn.address, insn.mnemonic, address
        write = tracked_write(insn, registers, addresses, read_literal)
        _, clobbered = insn.regs_access()
        for reg in clobbered:
            registers.pop(reg, None)
        if write is not None:
            registers[write[0]] = write[1]
        if insn.id in (arm.ARM_INS_BL, arm.ARM_INS_BLX):
            for reg in CALL_CLOBBERS:
                registers.pop(reg, None)
        elif insn.cc == arm.ARM_CC_AL and (insn.group(CS_GRP_JUMP) or arm.ARM_REG_PC in clobbered):
            registers.clear()


def linked_accesses(elf):
    sections = list(elf.iter_sections())
    executable = {index for index, section in enumerate(sections)
                  if section['sh_flags'] & 4 and section['sh_size']}
    mappings = {index: {} for index in executable}
    callback_table = None
    for symbol in elf.get_section_by_name('.symtab').iter_symbols():
        if symbol.name == '__xpp_stock_veneers_start':
            callback_table = symbol['st_value']
        index = symbol['st_shndx']
        if index not in mappings:
            continue
        name = symbol.name.split('.')[0]
        if name in ('$a', '$t', '$d'):
            mappings[index][symbol['st_value']] = name
    literals = [(section['sh_addr'], section.data()) for section in sections
                if section['sh_flags'] & 3 == 2 and section['sh_type'] != 'SHT_NOBITS']

    def read_literal(address):
        for base, data in literals:
            if 0 <= address - base <= len(data) - 4:
                return struct.unpack_from('<I', data, address - base)[0]
        return None

    assert executable
    for index, locations in mappings.items():
        section = sections[index]
        start = section['sh_addr']
        data = section.data()
        if start == callback_table:
            locations.setdefault(start, '$d')   # linker-script words, which carry no mapping symbol
        assert start in locations, section.name
        boundaries = [*sorted(locations), start + len(data)]
        for address, end in zip(boundaries, boundaries[1:]):
            if locations[address] == '$d':
                continue
            mode = {'$a': CS_MODE_ARM, '$t': CS_MODE_THUMB}[locations[address]]
            yield from high_window_accesses(data[address - start:end - start], address, read_literal, mode)


def test_direct_load_and_store_are_detected():
    # movw r2,#0; movt r2,#0xf000; ldr r0,[r2,#4]; str r0,[r2,#8]
    code = struct.pack('<4I', 0xe3002000, 0xe34f2000, 0xe5920004, 0xe5820008)
    assert list(high_window_accesses(code, 0x1000, lambda _: None)) == [
        (0x1008, 'ldr', 0xf0000004), (0x100c, 'str', 0xf0000008)]


def test_pc_relative_flash_pointer_is_detected():
    # ldr r2,[pc,#0]; ldr r0,[r2] (the caller resolves the literal pool).
    code = struct.pack('<2I', 0xe59f2000, 0xe5920000)
    literals = {0x1008: 0xf0000000}
    assert list(high_window_accesses(code, 0x1000, literals.get)) == [
        (0x1004, 'ldr', 0xf0000000)]


def test_passing_flash_address_as_an_argument_is_allowed():
    # movw r0,#0; movt r0,#0xf000; bl <stock>
    code = struct.pack('<3I', 0xe3000000, 0xe34f0000, 0xeb000020)
    assert not list(high_window_accesses(code, 0x1000, lambda _: None))


@pytest.mark.parametrize('build', [
    pytest.param(REQUEST, id='xt20-211', marks=pytest.mark.ninja_build(REQUEST)),
    pytest.param(X100F_REQUEST, id='x100f-212', marks=pytest.mark.ninja_build(X100F_REQUEST)),
])
def test_linked_backup_mods_do_not_access_flash_window(build):
    generation = mod_ninja_xpp.build(build)
    manifest = json.loads((generation / 'manifest.json').read_bytes())
    assert manifest['target'] == build.target
    assert 'internal-data-backup' in {mod['name'] for mod in manifest['mods']}
    assert 'FM_InternalBackup_status' in manifest['symbols']
    with (generation / 'mods.elf').open('rb') as stream:
        violations = list(linked_accesses(ELFFile(stream)))
    assert not violations, [(f'{pc:#010x}', op, f'{address:#010x}')
                            for pc, op, address in violations]


def test_dynamic_offset_from_flash_base_is_detected():
    # add r2,r3,#0xf0000000; ldr r0,[r2] (r3 is a dynamic offset).
    code = struct.pack('<2I', 0xe283220f, 0xe5920000)
    assert list(high_window_accesses(code, 0x1000, lambda _: None)) == [
        (0x1004, 'ldr', 0xf0000000)]


def test_high_half_alone_is_sufficient_to_detect_device_access():
    code = struct.pack('<2I', 0xe34f2000, 0xe5920000)
    assert list(high_window_accesses(code, 0x1000, lambda _: None)) == [
        (0x1004, 'ldr', 0xf0000000)]


def test_thumb_accesses_are_detected():
    # movw r2,#0; movt r2,#0xf000; ldr r0,[r2,#4]; adds r2,#8; str r0,[r2]
    code = struct.pack('<7H', 0xf240, 0x0200, 0xf2cf, 0x0200, 0x6850, 0x3208, 0x6010)
    assert list(high_window_accesses(code, 0x1000, lambda _: None, CS_MODE_THUMB)) == [
        (0x1008, 'ldr', 0xf0000004), (0x100c, 'str', 0xf0000008)]


def test_thumb_literal_load_aligns_the_program_counter():
    # nop; ldr r2,[pc,#4]; ldr r0,[r2]: PC reads 0x1004, not 0x1006.
    code = struct.pack('<3H', 0xbf00, 0x4a01, 0x6810)
    literals = {0x1008: 0xf0000000}
    assert list(high_window_accesses(code, 0x1000, literals.get, CS_MODE_THUMB)) == [
        (0x1004, 'ldr', 0xf0000000)]


def test_thumb_flash_address_as_an_argument_is_allowed():
    # movw r0,#0; movt r0,#0xf000; blx r3
    code = struct.pack('<5H', 0xf240, 0x0000, 0xf2cf, 0x0000, 0x4798)
    assert not list(high_window_accesses(code, 0x1000, lambda _: None, CS_MODE_THUMB))
