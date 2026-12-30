"""Build, bind and feed the XP5 SD boot v2 loader (firmware/x-processor-5/sd-boot-v2-loader).

`build` compiles the loader once through the shared Ninja edges; it holds no body fact and runs at
any page. `binding` turns a body's published facts into the values of `struct sdb2_binding`,
`bind` writes them into a copy of the image and `payload` encodes FUJIMOD.BIN. Packaging
marble_init.bin is the FujiMod packager's job; it carries the compiled loader as an asset:

    python -m tools.sd_boot.xp5_sd_boot_v2_loader --write-asset
    python -m tools.sd_boot.xp5_sd_boot_v2_loader --check-asset
    python -m tools.sd_boot.xp5_sd_boot_v2_loader --write-asset --variant xe5 --assets DIRECTORY
"""
from dataclasses import dataclass
import argparse
import io
import json
from pathlib import Path
import struct
import subprocess
import sys
import zlib

from elftools.elf.elffile import ELFFile

from decomp.tools import build_toolchain, mod_ninja_compile, mod_ninja_link
from tools import firmware_registry as registry

SOURCE = registry.ROOT / 'firmware/x-processor-5/sd-boot-v2-loader'
V1 = registry.ROOT / 'firmware/x-processor-5/sd-boot-v1-loader'
LIB = registry.ROOT / 'decomp/mods/lib'
TOOLCHAIN = 'arm-gnu-9.2.1-aarch64'
ASSET = registry.ROOT / 'fujimod/crates/recovery/assets/sd-boot-v2-xp5-loader.generated'
# What the FujiMod packager fills or branches to.
ASSET_SYMBOLS = ('sdb2_entry', 'sdb2_binding', 'setup_sd_board')
LINK_BASE = 0x100000
FLAGS = ('-ffreestanding', '-fno-pic', '-fno-pie', '-fno-stack-protector', '-fno-lto',
         '-fno-common', '-ffunction-sections', '-fdata-sections', '-fno-asynchronous-unwind-tables',
         '-fno-delete-null-pointer-checks', '-fno-tree-loop-distribute-patterns', '-O2',
         '-mstrict-align', '-mcpu=cortex-a53', '-mgeneral-regs-only', '-DX70_FATFS_BOOT',
         '-Wall', '-Werror')
UNITS = (
    *(SOURCE / name for name in ('entry.S', 'stub.S', 'sdb2_prelude.c', 'sdb2_stock.c',
                                 'sdb2_load.c', 'sdb2_install.c', 'sdb2_lamp.c', 'bindings.c')),
    *(V1 / name for name in ('flash_boot.c', 'board.c', 'xh2_host.c')),
    *(LIB / name for name in ('sd-host/xp5/sd_host.c', 'sd-host/xp5/sd_card.c', 'sd-host/xp5/sd_pio.c',
                              'sd-host/xp5/sd_inherited.c',
                              'fatfs/upstream/ff.c', 'fatfs/upstream/ffunicode.c', 'fatfs/diskio.c', 'fatfs/fatfs.c',
                              'libc/string.c', 'checksum/crc32.c',
                              'word-access/word_access.c')),
)
# The card start every build compiles one of (sdb2.h, `sdb2_card_start`).
CARD_START = SOURCE / 'sdb2_card_cold.c'
INCLUDES = (SOURCE, V1, *(LIB / name for name in (
    'sd-host/xp5/include', 'sd-protocol/include', 'fatfs/upstream', 'fatfs/private', 'fatfs/include', 'checksum/include',
    'word-access/include', 'xp5-staged-file/include')))


@dataclass(frozen=True)
class Variant:
    flags: tuple[str, ...]
    card_start: Path
    limit: int | None = None     # bytes the body has for the image


# The standard build reads exFAT: SD cards over 32 GB come formatted that way. FatFs keeps its
# name buffers on the stack: an open takes about 1.3 KiB of it.
STANDARD_FLAGS = ('-DX70_FATFS_EXFAT',)
# Other builds of the same sources, by the recipe's `card_loader` (FujiMod's recipe names its card
# loaders after the body: the v1 X-E5 loader is `xe5` too). The X-E5's setup is 0x2c000 bytes,
# which leaves an SRAM window of 0x7800 bytes above its stack, and its SD host must stay as the
# boot ROM left it: a build for size with a 1 KiB read buffer and the inherited-host card start,
# the sequence the v1 X-E5 loader shares (sd-boot-v1-loader/board.c, lib/sd-host/xp5/sd_inherited.c).
# It stages files for the resident loader (SDB2_STAGE_FILES); the standard build refuses a stage
# table, so its bytes are those of the asset every other body's packager carries.
# It reads exFAT as well as FAT32, as the X-E5's SD boot v1 loader does: the camera formats cards
# of 64 GB and more as exFAT. The 4,408 bytes of FatFs code that adds come out of the loader's own
# stack, 4 KiB here instead of 8: the deepest path, an exFAT open down to a block read, uses
# 2.0 KiB (test_xp5_sd_boot_v2_loader.py measures it).
VARIANTS = {
    'xe5': Variant(('-Os', '-DSDB2_BOUNCE_BYTES=1024', '-DSDB2_STAGE_FILES', *STANDARD_FLAGS,
                    '-DSDB2_STACK_BYTES=4096'),
                   SOURCE / 'sdb2_card_inherited.c', 0x7800),
    # The standard build that also takes a stage table (sdb2.h, SDB2_FLAG_STAGE).
    'stage': Variant((*STANDARD_FLAGS, '-DSDB2_STAGE_FILES'), CARD_START),
}
# The recipe's name of the build every body without a `card_loader` carries.
STANDARD = 'standard'


def card_loader_variant(card_loader):
    """The `VARIANTS` key of a recipe's `card_loader`, None for the standard build. A card loader
    that has no SD boot v2 build is refused, never checked against the standard one."""
    if card_loader in (None, STANDARD):
        return None
    if card_loader not in VARIANTS:
        raise ValueError(f'card loader {card_loader!r} has no SD boot v2 loader build '
                         f'(builds: {STANDARD}, {", ".join(sorted(VARIANTS))})')
    return card_loader


# PC-relative relocations only (PREL, ADR/ADRP, ADD/LDST low 12 bits, branches): the image runs at
# whatever page the packager chooses.
RELOCATIONS = frozenset((261, 274, 275, 277, 278, 279, 280, 282, 283, 284, 285, 286, 299))

# The order of struct sdb2_binding, every field a u64.
BINDING = (
    'abi', 'controller', 'aperture', 'window_mask', 'clock', 'commit', 'flash_polls',
    *(f'pin{n}_{part}' for n in range(6) for part in ('address', 'value')),
    'lamp_pio', 'lamp_clock', 'lamp_clock_mask', 'lamp_reset', 'lamp_reset_mask', 'lamp_green',
    'lamp_red', 'lamp_pin', 'header_copy', 'header_crc32', 'setup_flash_offset', 'setup_base',
    'setup_size', 'setup_crc32', 'setup_limit', 'initializer_call', 'initializer_call_word',
    'initializer', 'delay', 'reset_base', 'reset_size', 'reset_crc32', 'call_site', 'call_word',
    'decode', 'padding_offset', 'padding_size', 'section4_address', 'section4_size',
    'window_address', 'window_size', 'staging_address', 'staging_size', 'poll_limit', 'startup_ms',
)
ID_BYTES = 32
BINDING_BYTES = 8 * len(BINDING) + ID_BYTES
FILE_HEADER = struct.Struct('<8sIIIIIIQ32s')
FILE_MAGIC, FILE_VERSION = b'FMSDB2\0\0', 1
# FUJIMOD.BIN flags (sdb2.h): the stub shows its result on the status lamp; the file ends with a
# stage table.
FLAG_LAMP = 1
FLAG_STAGE = 2
# struct sdb2_stage_table's count and reserved word, then struct sdb2_stage_request per file; the
# descriptor the loader writes in front of a staged file (lib/xp5-staged-file).
STAGE_TABLE, STAGE_REQUEST, STAGE_REQUESTS = struct.Struct('<II'), struct.Struct('<II32s'), 4
STAGED_HEADER_BYTES = 32
# The board operations and host prelude the image's zero templates hold (board.h).
BOARD = struct.Struct('<QII' + 'QIIII' * 48)


@dataclass(frozen=True)
class Loader:
    elf: Path
    image: bytes                 # entry at offset 0, zero-filled .bss included
    symbols: dict[str, int]      # offsets into the image


def build(root, variant=None):
    """Compile and link the loader under the build directory `root`; `variant` names one of
    `VARIANTS`, None the build every other body's packager carries."""
    repository = registry.ROOT
    toolchain = build_toolchain.resolve(TOOLCHAIN, repository,
                                        build_toolchain.native_root(repository))
    chosen = VARIANTS[variant] if variant else None
    flags = (*FLAGS, *(chosen.flags if chosen else STANDARD_FLAGS),
             *(flag for path in INCLUDES for flag in ('-I', str(path))),
             '-idirafter', str(LIB / 'libc/include'))
    headers = tuple(sorted(path for directory in INCLUDES for path in directory.glob('*.h')))
    objects = tuple(mod_ninja_compile.build_object(mod_ninja_compile.ObjectEdge(
        Path(toolchain.cc), source.resolve(), flags, headers), root=Path(root))
        for source in (*UNITS, chosen.card_start if chosen else CARD_START))
    script = (SOURCE / 'loader.ld').resolve()
    try:
        linked = mod_ninja_link.build(mod_ninja_link.LinkEdge(
            Path(toolchain.ld), script, objects, inputs=(script,),
            flags=('--gc-sections', '--no-undefined', '--emit-relocs')), root=Path(root))
    except subprocess.CalledProcessError as error:
        raise ValueError(f'loader link failed:\n{error.stdout or ""}{error.stderr or ""}') from error
    loader = read(linked.elf)
    if chosen and chosen.limit is not None and len(loader.image) > chosen.limit:
        raise ValueError(f'the {variant} loader has {len(loader.image)} bytes, '
                         f'its body room for {chosen.limit}')
    return loader


def read(path):
    elf = ELFFile(io.BytesIO(Path(path).read_bytes()))
    for section in elf.iter_sections():
        if section['sh_type'] == 'SHT_RELA':
            if not elf.get_section(section['sh_info'])['sh_flags'] & 2:
                continue
            for relocation in section.iter_relocations():
                if relocation['r_info_type'] not in RELOCATIONS:
                    raise ValueError(f"loader relocation {relocation['r_info_type']} "
                                     f"in {section.name} is position dependent")
    image = bytearray()
    for name in ('.text', '.rodata', '.data', '.bss'):
        section = elf.get_section_by_name(name)
        if section is None:
            continue
        offset = section['sh_addr'] - LINK_BASE
        image.extend(bytes(offset + section['sh_size'] - len(image)))
        if section['sh_type'] != 'SHT_NOBITS':
            image[offset:offset + section['sh_size']] = section.data()
    symbols = {symbol.name: symbol['st_value'] - LINK_BASE
               for symbol in elf.get_section_by_name('.symtab').iter_symbols()
               if symbol.name and symbol['st_value'] >= LINK_BASE
               and symbol['st_shndx'] != 'SHN_UNDEF'}
    if symbols['sdb2_entry']:
        raise ValueError('the loader entry is not at offset 0')
    return Loader(Path(path), bytes(image), symbols)


def binding(facts, recipe, *, window, staging, setup_limit, poll_limit=1000000, startup_ms=500):
    """`struct sdb2_binding` values from a body's sd-boot-v2 facts and XP5 recovery recipe.
    `window` is the resident mod region and `staging` free DRAM, each (address, size)."""
    xp5 = recipe['xp5']
    flash, lamp, base = xp5['flash'], xp5['lamp'], xp5['base']
    if facts['firmware_id'] != recipe['firmware_id'] or facts['update_sha256'] != recipe['source_sha256']:
        raise ValueError('the facts and the recipe describe different updates')
    if len(flash['pins']) != 6:
        raise ValueError('the recipe declares other than six flash pins')
    reset, load = facts['reset_stage'], facts['section4_load']
    values = dict(
        abi=1, controller=flash['controller'], aperture=flash['aperture'],
        window_mask=flash['window_mask'], clock=flash['clock'], commit=flash['clock_commit'],
        flash_polls=1000000,
        lamp_pio=lamp['pio_base'], lamp_clock=lamp['clock_address'],
        lamp_clock_mask=lamp['clock_mask'], lamp_reset=lamp['reset_address'],
        lamp_reset_mask=lamp['reset_mask'], lamp_green=lamp['green_port'],
        lamp_red=lamp['red_port'], lamp_pin=lamp['pin'],
        header_copy=base + 0x3a800, header_crc32=facts['header']['crc32'],
        setup_flash_offset=facts['setup']['flash_offset'], setup_base=base,
        setup_size=facts['setup']['size'], setup_crc32=facts['setup']['crc32'],
        setup_limit=setup_limit, initializer_call=facts['initializer_call']['address'],
        initializer_call_word=facts['initializer_call']['word'],
        initializer=xp5['initializer']['address'], delay=xp5['delay']['address'],
        reset_base=reset['load_address'], reset_size=reset['size'], reset_crc32=reset['crc32'],
        call_site=load['call_site'], call_word=load['call_word'], decode=load['decode'],
        padding_offset=load['padding']['address'], padding_size=load['padding']['size'],
        section4_address=facts['section4']['load_address'], section4_size=facts['section4']['size'],
        window_address=window[0], window_size=window[1], staging_address=staging[0],
        staging_size=staging[1], poll_limit=poll_limit, startup_ms=startup_ms,
    )
    for n, pin in enumerate(flash['pins']):
        values[f'pin{n}_address'], values[f'pin{n}_value'] = pin['address'], pin['value']
    check_placement(facts, window, staging)
    return values


def check_placement(facts, window, staging):
    """The resident window and the staging buffer overlap no section of the firmware."""
    extents = [(f"section {row['id']}", row['address'], row['size']) for row in facts['sections']]
    reset = facts['reset_stage']
    extents.append(('the reset stage', reset['load_address'], reset['size']))
    for what, (address, size) in (('the resident window', window), ('the staging buffer', staging)):
        for name, start, length in extents:
            if address < start + length and start < address + size:
                raise ValueError(f'{what} overlaps {name}')


def pack_binding(values, firmware_id):
    if set(values) != set(BINDING):
        raise ValueError(f'binding fields differ: {sorted(set(values) ^ set(BINDING))}')
    identity = firmware_id.encode('ascii')
    if not 0 < len(identity) < ID_BYTES:
        raise ValueError('the firmware id does not fit the binding')
    return struct.pack(f'<{len(BINDING)}Q{ID_BYTES}s', *(values[name] for name in BINDING), identity)


def bind(loader, values, firmware_id, board=None):
    """A copy of the image with the binding (and, from the recipe, the SD board) filled in."""
    image = bytearray(loader.image)

    def put(symbol, data):
        at = loader.symbols[symbol]
        image[at:at + len(data)] = data

    put('sdb2_binding', pack_binding(values, firmware_id))
    if board is not None:
        operations = [(o['address'], o['mask'], o['value'], o['kind'], 0)
                      for o in board['operations']]
        if len(operations) > 48:
            raise ValueError('too many SD board operations')
        operations += [(0,) * 5] * (48 - len(operations))
        put('setup_sd_board', BOARD.pack(board['host'], board['timeout_setting'],
                                         len(board['operations']),
                                         *(value for row in operations for value in row)))
    return bytes(image)


def stage_table(facts, stage, *, window, staging=None):
    """The stage table for `stage`, rows of (address, capacity, path): files the loader copies to
    DRAM before the firmware starts. Each lies outside every section, the reset stage, the
    resident `window`, the loader's `staging` buffer when the caller knows it, and the others;
    the loader checks the same against its binding. Only a loader variant built with
    SDB2_STAGE_FILES takes the table."""
    stage = list(stage)
    if not 0 < len(stage) <= STAGE_REQUESTS:
        raise ValueError(f'a stage table holds one to {STAGE_REQUESTS} files')
    extents = [(f"section {row['id']}", row['address'], row['size']) for row in facts['sections']]
    reset = facts['reset_stage']
    extents += [('the reset stage', reset['load_address'], reset['size']),
                ('the resident window', *window)]
    if staging is not None:
        extents.append(('the staging buffer', *staging))
    rows = []
    for address, capacity, path in stage:
        name = path.encode('ascii')
        if address % 64 or capacity % 64 or capacity <= STAGED_HEADER_BYTES \
                or address + capacity > 0xffffffff:
            raise ValueError(f'{path}: the stage request is not 64-byte aligned memory below 4 GiB')
        if not 0 < len(name) < 32 or path.startswith('/') or '\\' in path:
            raise ValueError(f'{path!r} is not a short path from the root of the SD card')
        for what, start, length in extents:
            if address < start + length and start < address + capacity:
                raise ValueError(f'{path}: the stage request overlaps {what}')
        extents.append((path, address, capacity))
        rows.append(STAGE_REQUEST.pack(address, capacity, name))
    return STAGE_TABLE.pack(len(rows), 0) + b''.join(rows)


def payload(facts, region_address, region, words, *, lamp=False, stage=b''):
    """FUJIMOD.BIN: the resident image and the section 4 words as (address, old, new).
    `lamp` asks the stub to show its result on the status lamp; `stage` is a `stage_table`."""
    section = facts['section4']
    first, end = section['load_address'], section['load_address'] + section['size']
    words = sorted(words)
    if len({address for address, _, _ in words}) != len(words):
        raise ValueError('a word is patched twice')
    for address, _, _ in words:
        if address % 4 or not first <= address <= end - 4:
            raise ValueError(f'{address:#x} is not a word of section 4')
    region = bytes(region) + bytes(-len(region) % 4)
    body = region + b''.join(struct.pack('<3I', *word) for word in words) + stage
    header = [FILE_MAGIC, FILE_VERSION, 0, FILE_HEADER.size + len(body), len(region), len(words),
              (FLAG_LAMP if lamp else 0) | (FLAG_STAGE if stage else 0),
              region_address, facts['firmware_id'].encode('ascii')]
    header[2] = zlib.crc32(FILE_HEADER.pack(*header) + body)
    return FILE_HEADER.pack(*header) + body


def asset(loader):
    """The FujiMod asset: the image and the offsets the packager binds."""
    layout = dict(schema=1, image_bytes=len(loader.image),
                  symbols={name: loader.symbols[name] for name in ASSET_SYMBOLS})
    return {'.bin': loader.image, '.json': (json.dumps(layout, indent=2) + '\n').encode()}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--write-asset', action='store_true')
    mode.add_argument('--check-asset', action='store_true')
    parser.add_argument('--variant', choices=sorted(VARIANTS),
                        help='the asset of this variant (sd-boot-v2-xp5-VARIANT-loader)')
    parser.add_argument('--assets', type=Path, default=ASSET.parent,
                        help="the FujiMod checkout's crates/recovery/assets directory")
    args = parser.parse_args(argv)
    name = ASSET.name.replace('-loader', f'-{args.variant}-loader') if args.variant else ASSET.name
    stale = 0
    built = build(registry.ROOT / 'out/ninja/sd-boot-v2-loader', args.variant)
    for suffix, data in asset(built).items():
        path = args.assets / (name + suffix)
        if args.write_asset:
            path.write_bytes(data)
        elif not path.is_file() or path.read_bytes() != data:
            print(f'{path.name} differs from a fresh build', file=sys.stderr)
            stale = 1
    return stale

if __name__ == '__main__':
    sys.exit(main())
