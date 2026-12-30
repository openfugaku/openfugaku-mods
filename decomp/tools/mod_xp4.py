"""X-Processor 4 mod backends.

`BODY` is the X-Processor 4 body (X-T3) of the SD card mod build in decomp/tools/mod_sd_card_a7.py,
shared with the X-Processor Pro backend (decomp/tools/mod_xpp.py); decomp/tools/mod_ninja_xpp.py
builds both through Ninja. It reads a mod's or library's "xp4" section, else its "xpp" one, so a
library written for the X-Processor Pro serves the X-T3 until it needs its own "xp4" part.
`load` is the separate freestanding diagnostic ELF loader.
"""
import hashlib
import io
import json
from pathlib import Path

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[2]

from decomp.tools import mod_sd_card_a7  # noqa: E402


ADDRESS, LIMIT = 0x100000, 0x110000


def digest(data):
    return hashlib.sha256(data).hexdigest()


def _inspect(data, entry):
    elf = ELFFile(io.BytesIO(data))
    if elf.elfclass != 32 or not elf.little_endian or elf['e_machine'] != 'EM_ARM':
        raise ValueError('Diagnostic ELF must be little-endian ARM32')
    if any(s.name.startswith('.x70mod') and s['sh_size'] for s in elf.iter_sections()):
        raise ValueError('Diagnostic ELF refuses hooks and shared sections')
    initialization = ('.init', '.fini', '.init_array', '.preinit_array', '.fini_array', '.ctors', '.dtors')
    if any(s['sh_size'] and any(s.name == n or s.name.startswith(n + '.') for n in initialization)
           for s in elf.iter_sections()):
        raise ValueError('Diagnostic ELF refuses implicit initialization and destruction')
    symbols = elf.get_section_by_name('.symtab')
    if symbols is None or any(s.name and s['st_shndx'] == 'SHN_UNDEF' for s in symbols.iter_symbols()):
        raise ValueError('Diagnostic ELF has unresolved imports')
    selected = symbols.get_symbol_by_name(entry) or []
    if len(selected) != 1 or selected[0]['st_info']['type'] != 'STT_FUNC':
        raise ValueError('Diagnostic entry must name one defined function')
    start = selected[0]['st_value']
    if start != elf['e_entry'] or start & 3:
        raise ValueError('Diagnostic entry must be aligned ARM code')
    segments = []
    executable = []
    for s in elf.iter_segments():
        if s['p_type'] != 'PT_LOAD' or not s['p_memsz']:
            continue
        a, size = s['p_vaddr'], s['p_memsz']
        if s['p_flags'] not in (4, 5, 6):
            raise ValueError('Diagnostic segment requires separate read/execute and read/write permissions')
        if s['p_paddr'] != a or not ADDRESS <= a < a + size <= LIMIT:
            raise ValueError('Diagnostic segment escapes isolated link window')
        if any(a < b + len(v) and b < a + size for b, v in segments):
            raise ValueError('Diagnostic ELF load segments overlap')
        segments.append((a, s.data() + bytes(size - s['p_filesz'])))
        if s['p_flags'] & 1:
            executable.append((a, a + size))
    if not any(a <= start < b for a, b in executable):
        raise ValueError('Diagnostic entry is not executable')
    return start, segments, executable


def load(result, directory):
    data = (Path(directory) / 'diagnostic.elf').read_bytes()
    if result.get('mode') != 'diagnostic' or result.get('ready_for_hardware') is not False:
        raise ValueError('Expected offline diagnostic metadata')
    if digest(data) != result['elf_sha256']:
        raise ValueError('Diagnostic ELF hash changed')
    entry, segments, executable = _inspect(data, result['entry_symbol'])
    actual = [dict(address=a, size=len(b), sha256=digest(b)) for a, b in segments]
    if entry != result['entry'] or actual != result['segments'] or executable != [tuple(v) for v in result['executable']]:
        raise ValueError('Diagnostic ELF layout changed')
    return segments


def cpu_profile(build_cpu, entry):
    """The mod build profile of an X-Processor 4 registry entry (its matching-build profile)."""
    return build_cpu.for_firmware(entry)


def boot(firmware_id, *, late_start=False):
    """The sources that deliver the boot events: the X-Processor 4 has no verified stock boot
    calls, so lib/xpp-settings' one late-start hook runs the three-event dispatcher after
    settings initialize. That hook replaces the first instruction of the target's checked
    `ui_display_off_policy`, so a body whose target binds the symbol, in its `symbols` or
    through its symbol map (a generated target, the X-T4 2.12), has a verified delivery;
    a body without it has none. late_start: the image has no lib/xpp-settings,
    so startup's own late_start.c owns that hook (a standalone card without mod settings)."""
    target = json.loads((mod_sd_card_a7.DECOMP / 'mods/targets' / f'{firmware_id}.json').read_text())
    symbols = {name: int(value, 0) for name, value in (target.get('symbols') or {}).items()}
    if 'ui_display_off_policy' not in symbols:
        from tools import firmware_registry
        entry = firmware_registry.load(target['firmware'])
        if not mod_sd_card_a7.symbol_map_addresses(target, entry, symbols, {'ui_display_off_policy'}):
            raise ValueError(f'{firmware_id} has no verified XP4 boot event delivery')
    event = mod_sd_card_a7.LIBS / 'event'
    startup = mod_sd_card_a7.LIBS / 'startup' / 'xp4' / 'arch' / 'arm32'
    includes = [event / 'include']
    sources = [('xp4-boot', startup / 'boot.c', includes), ('xp4-boot-stack', startup / 'boot_stack.S', [])]
    if late_start:
        sources.append(('xp4-late-start', startup / 'late_start.c', []))
    return sources


BODY = mod_sd_card_a7.CardBody(
    label='X-Processor 4', section_keys=('xp4', 'xpp'), target_define='-DXP4_TARGET=1',
    late_start_symbols=('xp4_settings_late_start', 'xpp_settings_late_start'), cpu=cpu_profile,
    installer='tools.sd_boot.xp4_mods', boot=boot)


def mod_specification(spec, target_name=None):
    return mod_sd_card_a7.mod_specification(BODY, spec, target_name)


def resolve_libraries(specs, target_name=None, *, library_root=None):
    return mod_sd_card_a7.resolve_libraries(BODY, specs, target_name, library_root=library_root)


def linker_script(address, size, icons=(), ranges='', data_region=None, data_region_writable=False):
    return mod_sd_card_a7.linker_script(address, size, icons, BODY.late_start_symbols, ranges,
                                        data_region=data_region, data_region_writable=data_region_writable)
