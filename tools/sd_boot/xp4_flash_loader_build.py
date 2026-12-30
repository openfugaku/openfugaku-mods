"""ARM build edges of the XP4 flash-loader stage and resident hooks.

Objects and links go through the shared Ninja edges (ObjectEdge and
LinkEdge). The module compiles the C in firmware/x-processor-4/flash-loader
once and links it twice: the transient stage (run address supplied by the
caller) and the resident hooks (code and data addresses supplied by the
caller). It also checks the result for unaligned accesses, undefined symbols
and unexpected relocations, because the MMU is off when the code runs.
"""
from dataclasses import dataclass
import io
from pathlib import Path
import re
import subprocess

from decomp.tools import build_toolchain, mod_ninja_compile, mod_ninja_link
from decomp.tools.ninja_graph import write_if_changed
from tools import firmware_registry as registry

SOURCE = registry.ROOT / 'firmware/x-processor-4/flash-loader'
TOOLCHAIN = 'arm-embedded-7.3.1-armv7a'
FLAGS = ('-std=gnu99', '-marm', '-march=armv7-a', '-mcpu=cortex-a9', '-mfloat-abi=soft', '-Os',
         '-mno-unaligned-access', '-ffreestanding', '-fno-builtin', '-fno-common', '-fno-pic',
         '-mword-relocations', '-fno-jump-tables', '-fno-strict-aliasing',
         '-fno-delete-null-pointer-checks', '-fno-tree-loop-distribute-patterns',
         '-fno-asynchronous-unwind-tables', '-fno-unwind-tables', '-ffunction-sections',
         '-fdata-sections', '-Wall', '-Wextra', '-Werror')
OBJECTS = ('ffl_core', 'ffl_stage', 'ffl_resident', 'ffl_hw_arm', 'ffl_entry', 'ffl_layout')
STAGE_OBJECTS = ('ffl_entry', 'ffl_core', 'ffl_stage', 'ffl_hw_arm')
RESIDENT_OBJECTS = ('ffl_entry', 'ffl_core', 'ffl_resident', 'ffl_hw_arm')
ALLOWED_RELOCATIONS = frozenset({'R_ARM_ABS32', 'R_ARM_CALL', 'R_ARM_JUMP24'})
ENTRY_SIZE = 0x100
IMAGE_FILE_OFFSET = 0x200
STAGE_SYMBOLS = ('ffl_entry', 'ffl_stage_main', 'ffl_header', 'ffl_stage_end', 'ffl_crc_table',
                 'ffl_stage_failed_id', 'ffl_stage_error')
RESIDENT_SYMBOLS = ('ffl_hook_handoff', 'ffl_hook_unit6', 'ffl_hook_overlay', 'ffl_hook_overlay_after', 'ffl_handoff_main',
                    'ffl_unit6_after', 'ffl_overlay_main')


@dataclass(frozen=True)
class StageBuild:
    elf: Path
    entry: bytes          # file bytes 0..0x100, linked at address 0
    image: bytes          # stage code and data, file offset 0x200, linked at run_address + 0x100
    run_address: int
    image_address: int
    bss_address: int
    bss_size: int
    symbols: dict[str, int]
    objects: dict[str, Path]


@dataclass(frozen=True)
class ResidentBuild:
    elf: Path
    code: bytes           # linked at code_address
    code_address: int
    data_address: int
    symbols: dict[str, int]


def tools():
    root = registry.ROOT
    return build_toolchain.resolve(TOOLCHAIN, root, build_toolchain.native_root(root))


def _binutil(name):
    linker = tools().ld
    return Path(str(linker)[:-2] + name)


def build_objects(root):
    """Compile each source once; both links share these objects."""
    toolchain = tools()
    flags = (*FLAGS, '-I', str(SOURCE))
    headers = tuple(sorted(SOURCE.glob('*.h')))
    objects = {}
    for name in OBJECTS:
        objects[name] = mod_ninja_compile.build_object(
            mod_ninja_compile.ObjectEdge(Path(toolchain.cc), (SOURCE / f'{name}.c').resolve(), flags, headers),
            root=Path(root))
    for name, path in objects.items():
        check_object(path)
    return objects


def _elf(data):
    from elftools.elf.elffile import ELFFile
    return ELFFile(io.BytesIO(data))


def _symbols(elf):
    table = elf.get_section_by_name('.symtab')
    return {symbol.name: symbol['st_value'] for symbol in table.iter_symbols()
            if symbol.name and symbol['st_shndx'] != 'SHN_UNDEF'}


def _section(elf, name):
    section = elf.get_section_by_name(name)
    return (section['sh_addr'], section.data(), section['sh_size'], section['sh_type']) if section else None


def has_unaligned_attribute(readelf_output):
    return 'Tag_CPU_unaligned_access' in readelf_output


_CONDITIONS = frozenset(('', 'eq', 'ne', 'cs', 'cc', 'hs', 'lo', 'mi', 'pl', 'hi', 'ls', 'ge', 'lt', 'gt', 'le'))


def _access_size(mnemonic):
    for prefix in ('ldr', 'str'):
        if mnemonic.startswith(prefix):
            rest = mnemonic[3:]
            break
    else:
        return None
    for suffix, size in (('', 4), ('b', 1), ('sb', 1), ('h', 2), ('sh', 2), ('d', 8)):
        if rest.startswith(suffix) and rest[len(suffix):] in _CONDITIONS:
            return size
    return None


def unaligned_accesses(disassembly):
    """Loads or stores with an immediate offset that is not a multiple of the access size."""
    found = []
    for line in disassembly.splitlines():
        fields = line.split('\t')
        if len(fields) < 4:
            continue
        size = _access_size(fields[2].strip())
        if size is None or '[' not in fields[3]:
            continue
        parts = [part.strip() for part in fields[3].split('[', 1)[1].split(']', 1)[0].split(',')]
        if parts[0] in ('sp', 'pc'):
            continue
        offset = 0
        if len(parts) > 1 and re.fullmatch(r'#-?\d+', parts[1]):
            offset = int(parts[1][1:])
        if offset % min(size, 4):
            found.append(line.strip())
    return found


def _run(command):
    done = subprocess.run(command, capture_output=True, text=True, check=False)
    if done.returncode:
        raise ValueError(f'{command[0]} failed: {done.stderr}')
    return done.stdout


def check_object(path):
    """Refuse unaligned-access permission and relocations the stage cannot honor."""
    if has_unaligned_attribute(_run([str(_binutil('readelf')), '-A', str(path)])):
        raise ValueError(f'{path.name} permits unaligned access')
    elf = _elf(Path(path).read_bytes())
    for section in elf.iter_sections():
        if section['sh_type'] in ('SHT_REL', 'SHT_RELA'):
            for relocation in section.iter_relocations():
                kind = _relocation_name(relocation['r_info_type'])
                if kind not in ALLOWED_RELOCATIONS:
                    raise ValueError(f'{path.name}: unexpected relocation {kind} in {section.name}')


def _relocation_name(number):
    from elftools.elf.enums import ENUM_RELOC_TYPE_ARM
    for name, value in ENUM_RELOC_TYPE_ARM.items():
        if value == number:
            return name
    return f'R_ARM_{number}'


def check_linked(path):
    disassembly = _run([str(_binutil('objdump')), '-d', str(path)])
    bad = unaligned_accesses(disassembly)
    if bad:
        raise ValueError(f'{Path(path).name} has unaligned loads or stores:\n' + '\n'.join(bad))
    return disassembly


def _link(edge, root):
    try:
        return mod_ninja_link.build(edge, root=root)
    except subprocess.CalledProcessError as error:
        raise ValueError('flash-loader link failed:\n' + (error.stdout or '') + (error.stderr or '')) from error


def build_stage(root, run_address):
    """Link the transient stage at run_address, a window-aligned address chosen by the caller."""
    if run_address & 0xfff or not 0 < run_address < 1 << 32:
        raise ValueError('The stage run address must be 4 KiB aligned')
    root = Path(root).resolve()
    objects = build_objects(root)
    script = SOURCE / 'ffl_stage.ld'
    linked = _link(mod_ninja_link.LinkEdge(
        Path(tools().ld), script.resolve(), tuple(objects[name] for name in STAGE_OBJECTS),
        symbols={'ffl_run_address': run_address}, flags=('--gc-sections', '--no-undefined'),
        inputs=(script.resolve(),)), root)
    check_linked(linked.elf)
    elf = _elf(linked.elf.read_bytes())
    entry = _section(elf, '.entry')
    image = _section(elf, '.image')
    bss = _section(elf, '.bss')
    symbols = _symbols(elf)
    if entry[0] != 0 or entry[2] > ENTRY_SIZE or image[0] != run_address + 0x100:
        raise ValueError('Unexpected stage section layout')
    return StageBuild(linked.elf, entry[1].ljust(ENTRY_SIZE, b'\0'), image[1], run_address, image[0], bss[0],
                      bss[2], {name: symbols[name] for name in STAGE_SYMBOLS}, objects)


def build_resident(code_address, data_address, root):
    """Link the resident hooks at code_address with their state block at data_address."""
    if code_address & 63 or data_address & 63:
        raise ValueError('The resident code and data addresses must be 64-byte aligned')
    root = Path(root).resolve()
    objects = build_objects(root)
    directory = root / 'flash-loader'
    directory.mkdir(parents=True, exist_ok=True)
    script = directory / f'resident-{code_address:08x}.ld'
    template = (SOURCE / 'ffl_resident.ld.in').read_text()
    write_if_changed(script, template.replace('@CODE@', f'0x{code_address:08x}'))
    linked = _link(mod_ninja_link.LinkEdge(
        Path(tools().ld), script.resolve(), tuple(objects[name] for name in RESIDENT_OBJECTS),
        symbols={'ffl_resident': data_address}, flags=('--gc-sections', '--no-undefined'),
        inputs=(script.resolve(), (SOURCE / 'ffl_resident.ld.in').resolve())), root)
    check_linked(linked.elf)
    elf = _elf(linked.elf.read_bytes())
    code = _section(elf, '.resident')
    symbols = _symbols(elf)
    if code[0] != code_address:
        raise ValueError('Unexpected resident section layout')
    return ResidentBuild(linked.elf, code[1], code_address, data_address,
                         {name: symbols[name] for name in RESIDENT_SYMBOLS})


def wire_layout(root):
    """The compiled ffl_wire_layout words, read from the ffl_layout object."""
    path = build_objects(root)['ffl_layout']
    elf = _elf(path.read_bytes())
    table = elf.get_section_by_name('.symtab')
    symbol = next(s for s in table.iter_symbols() if s.name == 'ffl_wire_layout')
    section = elf.get_section(symbol['st_shndx'])
    data = section.data()[symbol['st_value']:symbol['st_value'] + symbol['st_size']]
    return tuple(int.from_bytes(data[i:i + 4], 'little') for i in range(0, len(data), 4))
