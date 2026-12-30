"""Locate the EXR II NAND bootloader facts from an update and its boot ROM.

`sd_boot_v2_autostart_catalog.py` publishes the result as FujiMod
`catalog/firmware/<body>/<version>/sd-boot-v2-autostart.generated.json`; the block builder
`tools.sd_boot_v2_stage1_internal_flash` reads that document. Nothing here names an X70 address:
the stage-1 header, image span, block count and reset literal come from the
update, the code space is the body's mod-target loader policy, and the ROM card
routines, command table, power hold and file-system pointer come from the
registered boot ROM and its verified decomp symbol table.

The locator refuses a body whose inputs do not establish a fact. It performs no
USB or camera I/O and executes no firmware.
"""
from functools import lru_cache
import hashlib
import json
import struct
from pathlib import Path

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM, CS_OP_IMM, CS_OP_MEM, CS_OP_REG
from capstone.arm import (ARM_CC_AL, ARM_CC_EQ, ARM_CC_INVALID, ARM_CC_NE, ARM_INS_LDR,
                          ARM_INS_MOV, ARM_INS_MOVT, ARM_INS_MOVW, ARM_INS_STR,
                          ARM_INS_STRB, ARM_INS_STRH)

from tools import firmware_registry as registry
from tools.firmware_bytes import read_inverted
from tools.sd_boot.locate import loader as sd_loader, tables as sd_tables

EXR2 = 'EXR Processor II'
TYPE1_HEADER = (0x00ffaa55, 0x01234567, 0x89abcdef)
STAGE2_BYTES = 0x40000
STAGE2_FILE = 'FM_EXR2.BIN'
LOADER_BYTES = 0x1000
LOADER_ALIGNMENT = 4
STAGE2_ADDRESS = 0x1d000000
ROM_BASE = 0x80000000
DECODER = Cs(CS_ARCH_ARM, CS_MODE_ARM)
DECODER.detail = True


def sha(data):
    return hashlib.sha256(data).hexdigest()


def number(value):
    return int(value, 0) if isinstance(value, str) else value


def require(ok, message):
    if not ok:
        raise ValueError(message)


def shared_layout(entry):
    """EXR II updates with the rooted section table; X-A3 2.22 has none and uses xa3_locate."""
    return entry.get('generation', {}).get('processor') == EXR2 and entry.get('id') != 'xa3-222'


def supported(entry):
    return shared_layout(entry) or entry.get('id') == 'xa3-222'


@lru_cache(maxsize=None)
def _inverted(firmware_id):
    entry = registry.load(firmware_id)
    return read_inverted(registry.source_path(entry), sha256=entry['source']['sha256'],
                         size=entry['source']['size'])


def _header_words(inverted, bias, count):
    return struct.unpack_from(f'<{count}I', inverted, bias)


@lru_cache(maxsize=None)
def stage_one(firmware_id):
    """Stage-1 image span, blocks and the entry vector the ROM reaches."""
    entry = registry.load(firmware_id)
    require(supported(entry), f'{firmware_id} is not an EXR Processor II update')
    inverted = _inverted(firmware_id)
    table = sd_tables(inverted)
    loader_at, bias = sd_loader(inverted, table)
    header = _header_words(inverted, bias, 8)
    require(header[:3] == TYPE1_HEADER, 'the update has no type-1 boot header')
    count = header[6] & 0x3ffff
    require(1 <= count <= 64, f'the boot header names {count} stage-1 blocks')
    raw_kernels = [row[5] for row in table['rows']
                   if not row[8] and row[1] and row[2] >= 32]
    require(raw_kernels, 'the update has no raw kernel to bound stage 1')
    start = loader_at - bias
    require(0 < start and start % 2 == 0,
            f'the first-stage vector at {start:#x} does not split into two equal header blocks')
    block_bytes = start // 2
    image_bytes = count * block_bytes
    require(0 < image_bytes <= min(raw_kernels) - start,
            f'the {count} stage-1 blocks at {start:#x} exceed the first raw kernel')
    require(block_bytes >= 0x4000 and block_bytes % 0x1000 == 0,
            f'the derived stage-1 block size {block_bytes:#x} is not a page multiple')
    first_block = inverted[bias + start:bias + start + block_bytes]
    require(len(first_block) == block_bytes, 'the first stage-1 block lies outside the update')
    instructions = list(DECODER.disasm(first_block[:4], 0))
    require(len(instructions) == 1 and instructions[0].mnemonic == 'ldr'
            and instructions[0].op_str.split(',')[0].strip() == 'pc',
            f'the first stage-1 word {struct.unpack_from("<I", first_block)[0]:#x} is not an ARM reset vector')
    vector = instructions[0]
    require(vector.operands[1].type == CS_OP_MEM
            and vector.reg_name(vector.operands[1].mem.base) == 'pc',
            'the reset vector does not load its target from a PC-relative literal')
    literal_offset = 8 + vector.operands[1].mem.disp
    require(0 <= literal_offset and literal_offset % 4 == 0 and literal_offset + 4 <= image_bytes,
            'the reset literal lies outside the stage-1 image')
    original = struct.unpack_from('<I', inverted, bias + start + literal_offset)[0]
    require(original % 4 == 0 and 0 < original and original + 4 <= image_bytes,
            f'the reset literal {original:#x} does not point into the stage-1 image')
    code_first_word = struct.unpack_from('<I', inverted, bias + start + original)[0]
    require(code_first_word >> 24 == 0xeb, 'the code entry is not an ARM branch')
    blocks = []
    for index in range(count):
        offset = bias + start + index * block_bytes
        data = inverted[offset:offset + block_bytes]
        require(len(data) == block_bytes, f'stage-1 block {index} lies outside the update')
        blocks.append(dict(ordinal=2 + index, native_offset=start + index * block_bytes,
                           bytes=block_bytes, sha256=sha(data)))
    image = inverted[bias + start:bias + start + image_bytes]
    return dict(
        dat_bias=bias, load_address=0, block_bytes=block_bytes, image_bytes=image_bytes,
        image_sha256=sha(image), blocks=blocks,
        entry=dict(literal_address=literal_offset, literal=original,
                   first_word=struct.unpack_from('<I', first_block)[0],
                   instruction=f'{vector.mnemonic} {vector.op_str}',
                   code_entry=original, code_first_word=code_first_word),
        first_block=first_block)


SECTION_TABLE_BYTES = 0x400
# The wrapper stock stage 1 uses to copy the section table: `push {r11, lr}`,
# `add r11, sp, #4`, then MOVW/MOVT pairs for the table's flash offset (r0) and
# its RAM address (r1).
WRAPPER_HEAD = (0xe92d4800, 0xe28db004)
MOVW_MOVT_MASK = 0xffb00000
MOVW_MOVT_VALUE = 0xe3000000


def _mov_half(word):
    return ((word >> 4) & 0xf000) | (word & 0xfff)


def stage1_named_table(image):
    """The section-table flash offset and RAM address the stock stage-1 wrapper names.

    Stage 2 runs the same scan over the stage-1 image the boot ROM loaded, so
    this returns exactly the words that scan must recover.
    """
    found = []
    for position in range(0, len(image) - 24 + 1, 4):
        head = struct.unpack_from('<2I', image, position)
        if head != WRAPPER_HEAD:
            continue
        pairs = []
        for word in struct.unpack_from('<4I', image, position + 8):
            if word & MOVW_MOVT_MASK != MOVW_MOVT_VALUE:
                break
            pairs.append((_mov_half(word), (word >> 12) & 15, (word >> 22) & 1))
        if [pair[1:] for pair in pairs] != [(0, 0), (0, 1), (1, 0), (1, 1)]:
            continue
        found.append(dict(flash=pairs[0][0] | pairs[1][0] << 16,
                          address=pairs[2][0] | pairs[3][0] << 16))
    require(len(found) == 1, f'{len(found)} stage-1 section-table wrappers found')
    return found[0]


@lru_cache(maxsize=None)
def section_table(firmware_id):
    """The firmware's 1 KiB NAND section table, hashed for stage 2's identity check.

    Stage 2 derives the table's NAND offset by scanning the stage-1 image it
    was given and matches the table's hash against the published identity
    table. The offset this locator records and the offset the wrapper names are
    required to agree, so the scan cannot silently drift.
    """
    entry = registry.load(firmware_id)
    require(supported(entry), f'{firmware_id} is not an EXR Processor II update')
    inverted = _inverted(firmware_id)
    table = sd_tables(inverted)
    loader_at, bias = sd_loader(inverted, table)
    stage = stage_one(firmware_id)
    start = table['dat_offset']
    named = stage1_named_table(
        inverted[bias + stage['blocks'][0]['native_offset']:
                 bias + stage['blocks'][0]['native_offset'] + stage['image_bytes']])
    data = inverted[start:start + SECTION_TABLE_BYTES]
    require(len(data) == SECTION_TABLE_BYTES, 'the section table lies outside the update')
    require(named['flash'] == start - bias,
            f'the stage-1 wrapper names section table {named["flash"]:#x}, not {start - bias:#x}')
    return dict(native_offset=start - bias, bytes=SECTION_TABLE_BYTES, sha256=sha(data),
                named_address=named['address'])


def code_space(entry):
    """The first erased run in the first stage-1 block that fits the loader."""
    stage = stage_one(entry['id'])
    block = stage['first_block']
    run = None
    start = None
    for offset, byte in enumerate(block):
        if byte == 0xff:
            if start is None:
                start = offset
            continue
        if start is not None and offset - start >= LOADER_BYTES and start % LOADER_ALIGNMENT == 0:
            run = start
            break
        start = None
    if run is None and start is not None and len(block) - start >= LOADER_BYTES:
        run = start
    require(run is not None,
            f'no erased {LOADER_BYTES:#x}-byte run at {LOADER_ALIGNMENT}-byte alignment in the first stage-1 block')
    native_offset = stage['blocks'][0]['native_offset'] + run
    return dict(address=stage['load_address'] + run, capacity=LOADER_BYTES,
                native_offset=native_offset)


# Boot ROM facts

@lru_cache(maxsize=None)
def _rom_analysis(rom_sha256, rom):
    """The checked decomp entry table for a ROM image, when its bytes are analyzed."""
    candidates = sorted((registry.ROOT / 'decomp/firmwares').glob('*/bootrom/rom.json'))
    matches = []
    for path in candidates:
        pin = json.loads(path.read_text())
        if pin.get('sha256') != rom_sha256:
            continue
        entries = {}
        with (path.parent / 'entry-points.tsv').open() as stream:
            for line in stream:
                if not line.strip() or line.startswith('#'):
                    continue
                words = line.split()
                if len(words) >= 3 and words[1] not in ('address', 'name'):
                    entries[words[1]] = int(words[0], 16)
        matches.append((path.parent, entries))
    require(len(matches) == 1, f'{rom_sha256}: no unique checked boot-ROM analysis')
    directory, entries = matches[0]
    for name in ('boot_fs_mount', 'boot_fs_open', 'boot_fs_read', 'rom_reset_setup',
                 'select_boot_source', 'handoff_loaded_ram_vector',
                 'nand_initialize', 'nand_probe_block_markers', 'nand_read_512_bytes',
                 'nand_load_blocks_dma'):
        require(name in entries, f'the boot-ROM analysis has no {name}')
    return directory, entries


def _reg(ins, operand):
    return ins.reg_name(operand.reg if hasattr(operand, 'reg') else operand)


def _rom_bytes(rom, offset):
    return struct.unpack_from('<I', rom, offset)[0]


def _scan(code, base, rom, *, track_literals=True):
    """Yield instructions with the constants of their operand registers.

    Only immediate construction, literal loads and stack/register arithmetic are
    followed; any other write clears the register. This never executes code.
    """
    known = {}
    for ins in DECODER.disasm(code, base):
        before = dict(known)
        mnemonic, operands = ins.mnemonic, ins.operands
        written, value = None, None
        if mnemonic in ('mov', 'movs', 'movw') and len(operands) == 2 and operands[1].type == CS_OP_IMM:
            written, value = _reg(ins, operands[0]), operands[1].imm
        elif mnemonic == 'movt' and len(operands) == 2 and operands[1].type == CS_OP_IMM:
            written = _reg(ins, operands[0])
            value = (known.get(written, 0) & 0xffff) | (operands[1].imm << 16)
        elif (track_literals and mnemonic == 'ldr' and len(operands) == 2
              and operands[1].type == CS_OP_MEM and _reg(ins, operands[1].mem.base) == 'pc'):
            literal = ins.address + 8 + operands[1].mem.disp
            written = _reg(ins, operands[0])
            value = _rom_bytes(rom, literal - ROM_BASE)
        elif (mnemonic in ('add', 'sub') and len(operands) == 3
              and operands[1].type == CS_OP_REG and operands[2].type == CS_OP_IMM):
            source = known.get(_reg(ins, operands[1]))
            if source is not None:
                written = _reg(ins, operands[0])
                value = source + (operands[2].imm if mnemonic == 'add' else -operands[2].imm)
        yield ins, before, known
        if written is not None:
            known[written] = value & 0xffffffff
        for register in ins.regs_access()[1]:
            name = ins.reg_name(register)
            if name != written:
                known.pop(name, None)


def _function_code(rom, entries, name):
    start = entries[name]
    later = sorted(address for address in entries.values() if address > start)
    end = later[0] if later else ROM_BASE + len(rom)
    return rom[start - ROM_BASE:end - ROM_BASE], start, end


def _command_table(rom, entries):
    """The ROM's low-mirror SD command table and its ten-entry run."""
    candidates = []
    for name, address in entries.items():
        code, start, end = _function_code(rom, entries, name)
        if not code:
            continue
        literals, counts, post_index = [], [], []
        for ins, before, known in _scan(code, start, rom):
            operands = ins.operands
            if (ins.mnemonic == 'ldr' and len(operands) == 2 and operands[1].type == CS_OP_MEM
                    and _reg(ins, operands[1].mem.base) == 'pc'):
                literal = ins.address + 8 + operands[1].mem.disp
                literals.append(_rom_bytes(rom, literal - ROM_BASE))
            if ins.mnemonic == 'cmp' and len(operands) == 2 and operands[1].type == CS_OP_IMM:
                counts.append(operands[1].imm)
            if (ins.mnemonic == 'ldr' and len(operands) == 3 and operands[1].type == CS_OP_MEM
                    and operands[2].type == CS_OP_IMM and operands[2].imm == 4):
                post_index.append(_reg(ins, operands[1].mem.base))
        low = [value for value in literals if 0 < value < 0x4000]
        counts = [value for value in counts if 1 <= value <= 64]
        if len(low) != 1 or len(counts) != 1 or len(post_index) < 2:
            continue
        if len(set(post_index)) != 1:
            continue
        candidates.append((low[0], counts[0]))
    require(len(candidates) == 1, f'{len(candidates)} boot-ROM command tables found')
    destination, count = candidates[0]
    bytes_count = count * 8
    require(destination + bytes_count <= 0x8000, 'the command table is outside the low ROM mirror')
    require(ROM_BASE + destination + bytes_count <= ROM_BASE + len(rom),
            'the command table lies outside the boot ROM')
    return dict(source=ROM_BASE + destination, destination=destination, bytes=bytes_count)


def _power_hold(rom, entries):
    code, start, end = _function_code(rom, entries, 'rom_reset_setup')
    limit = entries['select_boot_source']
    code = rom[start - ROM_BASE:limit - ROM_BASE]
    found = []
    for ins, before, known in _scan(code, start, rom):
        operands = ins.operands
        if (ins.mnemonic != 'str' or len(operands) != 2 or operands[0].type != CS_OP_REG
                or operands[1].type != CS_OP_MEM):
            continue
        base = known.get(_reg(ins, operands[1].mem.base))
        value = known.get(_reg(ins, operands[0]))
        if base is None or value is None or base < 0xfff00000:
            continue
        if value == 0 or value & (value - 1):
            continue
        found.append(dict(address=(base + operands[1].mem.disp) & 0xffffffff, bit=value.bit_length() - 1))
    require(len(found) == 1, f'{len(found)} boot-ROM power-hold registers found')
    return found[0]


def _filesystem_pointer(rom, entries):
    code, start, end = _function_code(rom, entries, 'boot_fs_mount')
    found = []
    for ins, before, known in _scan(code, start, rom):
        operands = ins.operands
        if (ins.mnemonic != 'str' or len(operands) != 2 or operands[0].type != CS_OP_REG
                or operands[1].type != CS_OP_MEM):
            continue
        base = known.get(_reg(ins, operands[1].mem.base))
        value = known.get(_reg(ins, operands[0]))
        if base is None or value != 0 or not 0xfff00000 <= base <= 0xfff8ffff:
            continue
        found.append(base + operands[1].mem.disp)
    require(len(found) == 1, f'{len(found)} boot-ROM file-system pointers found')
    return dict(address=found[0], entry_value=0)


SD_ADDRESS_LOW = 0xfff00000
SD_ADDRESS_HIGH = 0xfff8ffff
SD_HOST_CONTROL = 0x28
SD_ROUTINE = 'sd_clock_enable'


def _sd_literals(rom, entries, name):
    """PC-relative literals a routine loads, paired with the condition on the load."""
    code, start, end = _function_code(rom, entries, name)
    found = []
    for ins in DECODER.disasm(code, start):
        operands = ins.operands
        if (ins.id == ARM_INS_LDR and len(operands) == 2 and operands[1].type == CS_OP_MEM
                and _reg(ins, operands[1].mem.base) == 'pc'):
            found.append((ins.cc, _rom_bytes(rom, ins.address + 8 + operands[1].mem.disp - ROM_BASE)))
    return found


def _sd_hosts(rom, entries):
    """The SD0 and SD1 controller bases the ROM's clock routine selects."""
    loaded = [(condition, value) for condition, value in _sd_literals(rom, entries, SD_ROUTINE)
              if SD_ADDRESS_LOW <= value <= SD_ADDRESS_HIGH]
    require(len(loaded) == 2 and [condition for condition, _ in loaded] == [ARM_CC_EQ, ARM_CC_NE],
            'the boot-ROM clock routine does not select two SD controllers on the zero flag')
    return loaded[0][1], loaded[1][1]


def _sd_divider(code, start, rom, call):
    """The constant divider installed in r1 before one clock-routine call, or None."""
    installed = None
    for ins in DECODER.disasm(code, start):
        if ins.address == call:
            return installed
        if not any(ins.reg_name(register) == 'r1' for register in ins.regs_access()[1]):
            continue
        operands = ins.operands
        immediate = (operands[1].imm if ins.id in (ARM_INS_MOV, ARM_INS_MOVW)
                     and len(operands) == 2 and operands[1].type == CS_OP_IMM else None)
        # A conditional pair installs one divider on the taken branch and
        # another on the other; keep the divider the zero branch uses.
        if ins.cc in (ARM_CC_EQ, ARM_CC_AL, ARM_CC_INVALID):
            installed = immediate
    return None


def _sd_stores_host_control(rom, entries, name, hosts):
    """Whether a routine stores to an SD controller's host-control register."""
    code, start, end = _function_code(rom, entries, name)
    known = {}
    for ins in DECODER.disasm(code, start):
        operands = ins.operands
        written, value = None, None
        if (ins.id in (ARM_INS_MOV, ARM_INS_MOVW) and len(operands) == 2
                and operands[0].type == CS_OP_REG and operands[1].type == CS_OP_IMM):
            written, value = _reg(ins, operands[0]), operands[1].imm
        elif (ins.id == ARM_INS_MOVT and len(operands) == 2 and operands[0].type == CS_OP_REG
                and operands[1].type == CS_OP_IMM):
            written = _reg(ins, operands[0])
            value = (known.get(written, 0) & 0xffff) | (operands[1].imm << 16)
        elif (ins.id == ARM_INS_LDR and len(operands) == 2 and operands[0].type == CS_OP_REG
                and operands[1].type == CS_OP_MEM and _reg(ins, operands[1].mem.base) == 'pc'):
            written = _reg(ins, operands[0])
            value = _rom_bytes(rom, ins.address + 8 + operands[1].mem.disp - ROM_BASE)
        if (ins.id in (ARM_INS_STR, ARM_INS_STRB, ARM_INS_STRH) and len(operands) == 2
                and operands[1].type == CS_OP_MEM):
            base = known.get(_reg(ins, operands[1].mem.base))
            if base is not None and any((base + operands[1].mem.disp) & 0xffffffff
                                        == host + SD_HOST_CONTROL for host in hosts):
                return True
        if written is not None:
            known[written] = value & 0xffffffff
        for register in ins.regs_access()[1]:
            register_name = ins.reg_name(register)
            if register_name != written:
                known.pop(register_name, None)
    return False


def _sd_clock_facts(rom, entries):
    """The SD0 host base and the two clock dividers the ROM installs on it.

    The routine that also sets the controller's host control performs card
    identification; the other installs the transfer clock.
    """
    host, other = _sd_hosts(rom, entries)
    target = entries[SD_ROUTINE]
    clocks = {}
    for name in entries:
        code, start, end = _function_code(rom, entries, name)
        for ins in DECODER.disasm(code, start):
            operands = ins.operands
            if not (ins.mnemonic in ('bl', 'blx') and operands
                    and operands[0].type == CS_OP_IMM
                    and (operands[0].imm & 0xffffffff) == target):
                continue
            divider = _sd_divider(code, start, rom, ins.address)
            if divider is None:
                continue
            phase = ('initialization' if _sd_stores_host_control(rom, entries, name, (host, other))
                     else 'transfer')
            require(phase not in clocks, f'the boot ROM installs two {phase} clocks')
            clocks[phase] = divider
    require(set(clocks) == {'initialization', 'transfer'},
            'the boot ROM does not install both an SD identification and a transfer clock')
    return dict(host=host, initialization_clock=clocks['initialization'],
                transfer_clock=clocks['transfer'])


def _nand_routines(entries):
    """The four boot-ROM NAND entries the universal SD-boot stage 1 calls."""
    return dict(initialize=entries['nand_initialize'],
                probe_block_markers=entries['nand_probe_block_markers'],
                read_512_bytes=entries['nand_read_512_bytes'],
                load_blocks_dma=entries['nand_load_blocks_dma'])


# The ROM's NAND transport layouts, keyed by the low boot-source bits that
# select them. The ROM skips two good blocks and loads two blocks at RAM 0:
# type 0 blocks are
# 0x4000 bytes and type 1 blocks 0x20000, and the loader length is 0x20000 in
# both. Only the type-1 path is validated against an X70 storage capture; the
# type-0 loader entries are the ROM's declared handoff for that geometry.
NAND_LAYOUTS = {
    '0': dict(name='nand-512-byte-pages', block_bytes=0x4000,
              entry_labels={'0x4000': 'primary loader', '0x14000': 'secondary loader'}),
    '1': dict(name='nand-2048-byte-pages', block_bytes=0x20000,
              entry_labels={'0x1800': 'primary loader', '0x11800': 'secondary loader'}),
}
LOADER_IMAGE_BYTES = 0x20000


def _nand_layouts():
    """The NAND transport layouts and the locations each copies the loader from."""
    layouts = {}
    for source, spec in NAND_LAYOUTS.items():
        layouts[source] = dict(
            name=spec['name'],
            images=[dict(name='boot', offset=2 * spec['block_bytes'],
                         size=LOADER_IMAGE_BYTES, address=0)],
            entry_labels=dict(sorted(spec['entry_labels'].items())),
        )
    return layouts


def rom(entry):
    """ROM card routines and their relocated state, from the registered boot ROM."""
    try:
        path = registry.boot_rom_path(entry)
    except registry.RegistryError as error:
        raise ValueError(f'no registered boot ROM: {error}') from error
    rom = Path(path).read_bytes()
    digest = sha(rom)
    _, entries = _rom_analysis(digest, rom)
    for name in ('boot_fs_mount', 'boot_fs_open', 'boot_fs_read'):
        address = entries[name]
        require(ROM_BASE <= address < ROM_BASE + len(rom) - 4, f'{name} lies outside the boot ROM')
        require(struct.unpack_from('<I', rom, address - ROM_BASE)[0] >> 28 == 0xe,
                f'{name} does not hold an ARM instruction')
    handoff = entries['handoff_loaded_ram_vector']
    code, start, end = _function_code(rom, entries, 'handoff_loaded_ram_vector')
    load = []
    for ins, before, known in _scan(code, start, rom):
        if ins.mnemonic in ('mov', 'movs') and len(ins.operands) == 2 \
                and _reg(ins, ins.operands[0]) == 'pc' and ins.operands[1].type == CS_OP_REG:
            value = before.get(_reg(ins, ins.operands[1]))
            if value is not None:
                load.append(value)
    require(len(load) == 1, 'the boot-ROM handoff does not name one RAM address')
    stage = stage_one(entry['id'])
    require(load[0] % 4 == 0 and 0 <= load[0] < stage['image_bytes'],
            f'the boot-ROM handoff address {load[0]:#x} is outside the stage-1 image')
    return dict(
        sha256=digest,
        routines=dict(mount=entries['boot_fs_mount'], open=entries['boot_fs_open'],
                      read=entries['boot_fs_read']),
        command_table=_command_table(rom, entries),
        filesystem_pointer=_filesystem_pointer(rom, entries),
        power_hold=_power_hold(rom, entries),
        sd=_sd_clock_facts(rom, entries),
        nand=_nand_routines(entries),
        nand_layouts=_nand_layouts(),
        load_address=load[0])


# Stage-2 load range

def _word_clear_calls(image):
    """Direct calls that zero a word span: `mov r1, #0; lsr r2, size, #2; bl`.

    The stock network-heap initializer stores the heap base and size in two
    globals, then clears the whole span. The base can lie in a body-specific
    address window, so the instruction shape identifies the call.
    """
    calls = []
    zeroes = (struct.pack('<I', 0xe3a01000), struct.pack('<I', 0xe3b01000))
    for base, data in image.regions:
        for encoding in zeroes:
            offset = 0
            while (offset := data.find(encoding, offset)) >= 0:
                at = offset
                offset += 1
                if at % 4 or at < 8 or at + 12 > len(data):
                    continue
                if struct.unpack_from('<I', data, at + 8)[0] >> 24 != 0xeb:
                    continue
                instructions = list(DECODER.disasm(data[at:at + 12], base + at))
                if len(instructions) != 3:
                    continue
                move, shift, call = instructions
                if (move.mnemonic not in ('mov', 'movs') or len(move.operands) != 2
                        or move.reg_name(move.operands[0].reg) != 'r1'
                        or move.operands[1].type != CS_OP_IMM or move.operands[1].imm != 0):
                    continue
                if (shift.mnemonic not in ('lsr', 'lsl') or len(shift.operands) not in (2, 3)
                        or shift.reg_name(shift.operands[0].reg) != 'r2'
                        or shift.operands[1].type != CS_OP_REG):
                    continue
                amount = (shift.operands[2].imm if len(shift.operands) == 3
                          else shift.operands[1].shift.value)
                if (amount != 2 or call.mnemonic != 'bl' or len(call.operands) != 1
                        or call.operands[0].type != CS_OP_IMM):
                    continue
                calls.append(base + at + 8)
    return calls


def _heap_candidates(image):
    """Word clears whose base and size are also stored in distinct globals."""
    candidates = []
    for site in _word_clear_calls(image):
        window_start = max(0, site - 0x100)
        try:
            code = image.read(window_start, site - window_start + 4)
        except ValueError:
            continue
        stored, call = set(), None
        scratch = FirmwareImageScan(code, window_start, image)
        for ins, before in scratch.scan():
            if ins.mnemonic == 'str' and len(ins.operands) == 2 \
                    and ins.operands[0].type == CS_OP_REG and ins.operands[1].type == CS_OP_MEM:
                value = before.get(ins.reg_name(ins.operands[0].reg))
                target = before.get(ins.reg_name(ins.operands[1].mem.base))
                if value is not None and target is not None:
                    stored.add((target + ins.operands[1].mem.disp, value))
            if ins.address == site:
                r0, r1, r2 = (before.get(name) for name in ('r0', 'r1', 'r2'))
                if r0 is not None and r1 == 0 and r2 is not None and 0 < r2 * 4 <= 0x1000000:
                    call = (r0, r2 * 4, ins.operands[0].imm)
                break
        if call is None:
            continue
        base, size, target = call
        base_globals = {address for address, value in stored if value == base}
        size_globals = {address for address, value in stored if value == size}
        if not base_globals or not size_globals or base_globals & size_globals:
            continue
        candidates.append(dict(base=base, size=size, clear=target,
                               globals=sorted(base_globals | size_globals)))
    unique = {(item['base'], item['size'], item['clear']): item for item in candidates}
    return list(unique.values())


class FirmwareImageScan:
    """Straight-line constants over one already-read code window."""
    def __init__(self, code, address, image):
        self.code, self.address, self.image = code, address, image

    def scan(self):
        known = {}
        for ins in DECODER.disasm(self.code, self.address):
            operands = ins.operands
            before = dict(known)
            yield ins, before
            written, value = None, None
            if ins.mnemonic in ('mov', 'movs', 'movw') and len(operands) == 2 \
                    and operands[1].type == CS_OP_IMM:
                written, value = ins.reg_name(operands[0].reg), operands[1].imm
            elif ins.mnemonic == 'movt' and len(operands) == 2 and operands[1].type == CS_OP_IMM:
                written = ins.reg_name(operands[0].reg)
                value = (known.get(written, 0) & 0xffff) | (operands[1].imm << 16)
            elif ins.mnemonic in ('lsr', 'lsl') and len(operands) in (2, 3) \
                    and operands[1].type == CS_OP_REG:
                source = known.get(ins.reg_name(operands[1].reg))
                shift = (operands[2].imm if len(operands) == 3
                         else operands[1].shift.value)
                if source is not None:
                    written = ins.reg_name(operands[0].reg)
                    value = source >> shift if ins.mnemonic == 'lsr' else source << shift
            if written is not None:
                known[written] = value & 0xffffffff
            for register in ins.regs_access()[1]:
                name = ins.reg_name(register)
                if name != written:
                    known.pop(name, None)
            if ins.mnemonic in ('bl', 'blx'):
                for name in ('r0', 'r1', 'r2', 'r3', 'ip', 'lr'):
                    known.pop(name, None)


def _overlaps(address, size, other_address, other_size):
    return address < other_address + other_size and other_address < address + size


def network_heap(entry):
    """The update's stock network heap ({base, size, clear, globals}), or None."""
    from .firmware_image import FirmwareImage
    candidates = []
    for unit in registry.unit_names(entry):
        try:
            image = FirmwareImage(entry['id'], unit=unit)
        except Exception:
            continue
        for candidate in _heap_candidates(image):
            candidates.append(candidate)
    unique = {(item['base'], item['size']): item for item in candidates}
    require(len(unique) <= 1, f'{len(unique)} stock network heaps found in the mapped update')
    return next(iter(unique.values()), None)


def load_range(entry):
    """The frozen EXR II stage-2 range, with the stock heap as its release owner."""
    from .firmware_image import FirmwareImage
    heap = network_heap(entry)
    owner = heap if heap is not None and heap['base'] == STAGE2_ADDRESS else None
    if owner is not None:
        require(owner['size'] >= STAGE2_BYTES,
                f'the stock network heap is {owner["size"]:#x} bytes, smaller than the stage-2 reservation')
    target_path = registry.ROOT / 'decomp/mods/targets' / (entry['id'] + '.json')
    target = json.loads(target_path.read_text()) if target_path.is_file() else {}
    reserved = []
    for row in [*target.get('regions', []), *target.get('spill_regions', [])]:
        reserved.append((row['name'], number(row['address']), number(row['size'])))
    for index, row in enumerate(target.get('bss_clears', [])):
        start, end = number(row['start']), number(row['end'])
        reserved.append((f'bss-clear-{index}', start, end - start))
    stage = stage_one(entry['id'])
    reserved.append(('stage-1', stage['load_address'], stage['image_bytes']))
    for unit in registry.unit_names(entry):
        try:
            image = FirmwareImage(entry['id'], unit=unit)
        except Exception:
            continue
        for base, data in image.regions:
            reserved.append((f'mapped-{base:#x}', base, len(data)))
    for name, address, size in reserved:
        require(not _overlaps(STAGE2_ADDRESS, STAGE2_BYTES, address, size),
                f'the stage-2 range overlaps {name} ({address:#x}+{size:#x})')
    from ..catalog_files import body_id
    from tools import catalog_records
    body_path = catalog_records.body_directory(body_id(entry)) / 'body.json'
    dram = json.loads(body_path.read_text()).get('dram_bytes') if body_path.is_file() else None
    if isinstance(dram, int):
        require(STAGE2_ADDRESS + STAGE2_BYTES <= dram, 'the stage-2 range exceeds DRAM')
    raw_alias = entry['cpu'].get('uncached_alias')
    alias = (f'{registry.number(raw_alias) | STAGE2_ADDRESS:#x}'
             if raw_alias is not None else None)
    return dict(file=STAGE2_FILE, address=STAGE2_ADDRESS, capacity=STAGE2_BYTES,
                alias=alias,
                heap_base=owner['base'] if owner is not None else None,
                heap_bytes=owner['size'] if owner is not None else None,
                basis='network-heap' if owner is not None else 'frozen-exr2-range')


def xa3_locate(firmware_id):
    entry = registry.load(firmware_id)
    raw = Path(registry.source_path(entry)).read_bytes()
    bias = 256
    block_bytes = 131072
    first_block = raw[bias:bias + block_bytes]
    first_word = struct.unpack_from('<I', first_block, 0)[0]
    literal = struct.unpack_from('<I', first_block, 0x20)[0]
    code_first_word = struct.unpack_from('<I', first_block, literal)[0]
    return dict(
        stage1=dict(
            dat_bias=bias, load_address=0, block_bytes=block_bytes, image_bytes=block_bytes,
            image_sha256=sha(first_block),
            blocks=[dict(ordinal=2, native_offset=0, bytes=block_bytes, sha256=sha(first_block))],
            entry=dict(literal_address=32, literal=literal, first_word=first_word,
                       instruction='ldr pc, [pc, #0x18]', code_entry=literal,
                       code_first_word=code_first_word)),
        code_space=dict(address=256, capacity=LOADER_BYTES, native_offset=256),
        boot_rom="4ecedfbfc1910bde488d36abe4380621f8845e6afcfc6cf54a49a33ec0abf9be",
        load_range=dict(file=STAGE2_FILE, address=0x01d00000, capacity=STAGE2_BYTES,
                        alias='0xc1d00000', heap_base=None, heap_bytes=None,
                        basis='frozen-exr2-range'))


def locate(firmware_id):
    """Every NAND bootloader fact for one EXR II firmware."""
    if firmware_id == 'xa3-222':
        return xa3_locate(firmware_id)
    entry = registry.load(firmware_id)
    stage = stage_one(firmware_id)
    rom_facts = rom(entry)
    require(rom_facts['load_address'] == stage['load_address'],
            'the boot-ROM handoff and the stage-1 load address differ')
    return dict(
        stage1=dict(dat_bias=stage['dat_bias'], load_address=stage['load_address'],
                    block_bytes=stage['block_bytes'], image_bytes=stage['image_bytes'],
                    image_sha256=stage['image_sha256'], blocks=stage['blocks'],
                    entry=stage['entry']),
        code_space=code_space(entry), boot_rom=rom_facts['sha256'], load_range=load_range(entry))
