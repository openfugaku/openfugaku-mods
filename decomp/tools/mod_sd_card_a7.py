"""Cortex-A7 SD card mod build shared by the X-Processor Pro and X-Processor 4 bodies.

Both processors run ThreadX on a Cortex-A7 and load mods from the SD card into one
qualified RAM region. This module holds the one mechanism (libraries, linker script, hook
planning, verification) that decomp/tools/mod_ninja_xpp.py runs as Ninja steps; a `CardBody`
names what differs per processor: the mod.json/lib.json sections it reads (`section_keys`,
most specific first), its compile define, the symbol its late-start check accepts, its CPU
profile and its SD card installer module. The bodies are decomp/tools/mod_xpp.py and
decomp/tools/mod_xp4.py.

The installer module (tools/sd_boot/xpp_mods.py, tools/sd_boot/xp4_mods.py) keeps the SD card
packer, `stock_image` (the unmodified SD card RAM image the hooks are planned against), the
audit declaration resolver and `load_target`. A build compiles the mods and the libraries
they name with the body's CPU profile, links them into one qualified SD card region with the
target's stock symbols, plans each hook record against the SD card's RAM image, and writes
region.bin, mods.elf, mods.map and manifest.json.

Sources compile in the same declaration environment mod.py gives X70/X-T1 builds: the
target's reviewed layout header (`mod_layout.prepare`, force-included) and the generated
`api.h` of the decompiled app (`headers.generate`). Their include directories are added
after the X-T20 ones, so no X-T20 header is shadowed. `api.h` declares the decompiled
functions from their definitions. Stock names resolve per target at link time. A library
compiled from its shared sources that has an `assets.json` runs its generators first, with this
target (`generate_library_assets`, as mod.py's asset step): their headers, often the
target's stock fallback, are on the include path of the library and of everything that
links it, and a generator without evidence for this target refuses the build
(`LibraryTargetBlocked`).

Only region hooks are supported: bl, b, word and instruction records (`FM_HOOK_*`);
overrides and the runtime stub of the EXR II builder are not. A mod's
`"libs"` name libraries (`decomp/mods/lib/NAME/lib.json`, as for X70 builds): each is
compiled once per build, however many mods list it, so a library can own stock hooks
that several mods use. Sections `.xpp.menu_entries.*` (declarations a menu library
collects from several mods) are linked sorted by name between
`__xpp_menu_entries_start` and `__xpp_menu_entries_end`. Likewise `.xpp.settings_files.*` and
`.xpp.late_start.*` (lib/xpp-settings registrations) between `__xpp_settings_files_start`/`_end`
and `__xpp_late_start_start`/`_end`. Boot subscribers use the common event ranges, and the
body's `boot` delivers them. Sections `.x70mod.menu_items` and
`.x70mod.menu_settings` (the X70_MENU_ITEM declarations lib/menu serves on this body)
follow them, between `__x70_menu_items_start`/`_end` and
`__x70_menu_settings_start`/`_end`, then `.xpp.stock_rows.*` (XPP_MENU_STOCK_ROWS
declarations lib/menu-stock-choices serves) and `.xpp.stock_lists.*` (its stock list
bindings), each sorted by name, between `__xpp_stock_rows_start`/`_end` and
`__xpp_stock_lists_start`/`_end`. Sections `.xpp.icons.NAME` (icon records an icon
library collects) follow them, sorted by name between `__xpp_icons_start` and
`__xpp_icons_end`, directly after the library's `.xpp.icons_head` (records the table
starts with); when the library defines `__xpp_icon_record_size` and
`__xpp_icon_id_base`, the link gives `__xpp_icons_count` and, per record,
`NAME__xpp_icon_id` (base + its index): link-time icon IDs across every mod on the SD card.
Selected immutable `.xpp.icon_vectors.NAME` inputs follow the table by default.
A region with `declarations_in_data` places those vectors and the linker-collected
declarations in the read-only prefix of the data-only region; the X-T20 updater pack
binds both resident read-only ranges.

Read-only data (every `.rodata` input, and what a library declares `X70_DATA_REGION`:
x70mod.h; section `.x70mod.data_region`, or `.x70mod.data_region.NAME` from assembly with
flags "a") links into the executable region's data region when the target names one
(`"data_region"` on the executable
`card_regions` entry, a non-executable entry of its own), between
`__x70mod_data_region_start` and `__x70mod_data_region_end`, and is written to
region-data.bin, a second manifest region the SD card composer places like the first. A data
region whose entry says `"writable": true` (qualified writable RAM) also takes `.data`,
`.x70mod.shared` and `.bss`, so the executable region keeps only code and the declaration
tables; otherwise the data region holds no writable or zero-initialized data besides
`X70_DATA_REGION_ZERO` buffers and the zero storage assigned by the link plan. On X-T20,
the Ninja link packs ordinary live read-only inputs into the executable region's `.rodata`
up to a code reserve. The linker-collected menu declarations, event subscribers and work
records stay in the data region. The icon table stays with the code because
`XPP_ICON_SLOT` records are filled at run time and stock reads the records as one contiguous
table. Their vector payloads link in the data region and the icon records reach them by pointer.
Explicit `X70_DATA_REGION` inputs retain their placement. A const table
a library declares `X70_CODE_RODATA` (section `.x70mod.code_rodata.NAME`) stays in the
executable region's read-only data with or without a data region, so a region that is short of
room does not take it. The data region holds no code, and no hook or branch enters it. A target
without a data region links all read-only inputs into `.rodata`.

No camera I/O.
"""
from dataclasses import dataclass
from pathlib import Path
import importlib
import io
import json
import re
import shlex
import struct
import subprocess
import sys
from typing import Callable

ROOT = Path(__file__).resolve().parents[2]      # the repository root (decomp/tools/mod_sd_card_a7.py)
# Callers import this file as decomp.tools.mod_sd_card_a7; its helpers (build_cpu, build_toolchain,
# mod) sit beside it and import by bare name.
from decomp.tools import mod_library_dependencies, mod_package_layout  # noqa: E402
from decomp.tools import stock_code  # noqa: E402

COMPILE = ('-ffreestanding -fno-builtin -fno-common -ffunction-sections -fdata-sections '
           '-fno-asynchronous-unwind-tables -fno-unwind-tables -fno-pic -fno-ident -Wall -Werror '
           # Shared X70/X-T1 library sources keep several one-line `if (x) y; z;` forms that the
           # X70 builder (no -Wall) accepts; the layout warning says nothing about their code.
           '-Wno-misleading-indentation')


def compile_flags(cpu):
    """The compiler flags of a card mod build: the processor profile's flags and its mod optimization level, then COMPILE."""
    return (*shlex.split(cpu.flags), cpu.mod_optimization, *shlex.split(COMPILE))


# Selects the API family both SD card bodies share (ThreadX software timers, xpp-settings, the
# storage async calls, no X70 kernel structs); body.target_define names the body itself.
CARD_TARGET_DEFINE = '-DA7_CARD_TARGET=1'
REGION_KINDS = {1, 2, 3, 5, 12}      # bl, b, word, insn, long-branch
XPP_HOOK_RECORD_SIZE = 20             # A32 x70mod_hook: kind/address/value/expected/name
XPP_HOOK_KIND_INSN = 5
XPP_HOOK_ADDRESS_OFFSET = 4
XPP_HOOK_VALUE_OFFSET = 8
XPP_HOOK_EXPECTED_OFFSET = 12
XPP_OBSERVER_ENTRY_SIZE = 60
XPP_OBSERVER_CALL_OFFSET = 36
XPP_OBSERVER_CONTINUATION_OFFSET = 56
XPP_HOOK_BRANCH_TO_TARGET_PLUS4 = 0xeaffffff
ICON_SECTION = '.xpp.icons.'     # section names shared with lib/xpp-*: one library set serves both bodies
DATA_REGION_SECTION = '.x70mod.data_region'   # X70_DATA_REGION in x70mod.h
CODE_RODATA_SECTION = '.x70mod.code_rodata'   # X70_CODE_RODATA in x70mod.h
DATA_REGION_ZERO_SECTION = '.x70mod.data_region_zero'   # X70_DATA_REGION_ZERO in x70mod.h
BULK_REGION_SECTION = '.x70mod.data_region_bulk'   # X70_DATA_REGION_BULK in x70mod.h
# The `.text` of the owners a second executable region names (`card_text_region`).
TEXT_REGION_SECTION = '.x70mod.text_region'
PERSIST_REGION_SECTION = '.x70mod.data_region_persist'   # X70_DATA_REGION_PERSIST in x70mod.h
LATE_REGION_SECTION = '.x70mod.data_region_late'   # X70_DATA_REGION_LATE in x70mod.h
DATA_TEXT_SECTION = '.x70mod.data_text'   # ordinary text linked into an executable data region
LIBS = ROOT / 'decomp/mods/lib'
DECOMP = ROOT / 'decomp'
HEADER = DECOMP / 'mods/include/x70mod.h'


BACKENDS = {'xpp': 'decomp.tools.mod_xpp', 'xp4': 'decomp.tools.mod_xp4'}


def target_path(target_name, device_selector=None):
    targets = DECOMP / 'mods/targets'
    if device_selector is not None:
        if type(device_selector) is not int or not 0 < device_selector < 256:
            raise ValueError('A Cortex-A7 device selector must be an integer between 1 and 255')
        targets = targets / target_name / f'device-{device_selector}'
    return targets / f'{target_name}.json'


def body_for_target(target_name, *, device_selector=None):
    """The `CardBody` of a target whose JSON declares an SD card backend ("xpp" or "xp4")."""
    backend = json.loads(target_path(target_name, device_selector).read_text()).get('backend')
    if backend not in BACKENDS:
        raise ValueError(f'{target_name} does not declare a Cortex-A7 card backend')
    if device_selector is not None and backend != 'xpp':
        raise ValueError(f'{target_name} does not declare device-selected XPP stock cards')
    return importlib.import_module(BACKENDS[backend]).BODY


def load_card_target(body, target_name, device_selector=None):
    """Resolve the same target document used for stock-word headers, linking and verification."""
    if device_selector is None:
        return body.card().load_target(target_name)
    return body.card().load_target(target_name, device_selector=device_selector)


@dataclass(frozen=True)
class CardBody:
    """What differs between processors that share this SD card-mod build.

    label: the processor's name in messages. section_keys: the mod.json and lib.json objects
    a build of this body reads, most specific first (the first one present replaces the
    shared "sources", "libs", "include" and "audit"; none present reads the shared keys).
    target_define: the compile definition that selects this firmware's stock calls and
    structures. late_start_symbols: the lib/xpp-settings symbols whose presence satisfies the
    linker script's late-start check. cpu: the mod build profile for a registry entry.
    installer: the dotted module of the SD card packer that provides `stock_image`,
    `load_target`, `resolve_audit` and `target_audit`. boot: a function of the firmware id that returns the sources
    `(object name, source path, include directories)` binding the boot events to this
    firmware's stock calls, or raises when the firmware has none. A selected
    payload passes its device selector to the XPP resolver."""
    label: str
    section_keys: tuple
    target_define: str
    late_start_symbols: tuple
    cpu: Callable
    installer: str
    boot: Callable

    def section(self, meta):
        """The meta object this body builds from: the first of its section keys present, else {}."""
        for key in self.section_keys:
            if meta.get(key) is not None:
                return meta[key]
        return {}

    def card(self):
        return importlib.import_module(self.installer)


class LayoutBlocked(ValueError):
    """A mod declares layout fields the target has no reviewed evidence for.

    mod.py's availability path turns the same messages into per-mod `layout` reasons
    (`mod_layout.requirements`) instead of failing the whole build; the backend raises
    them so a probe can report the field names."""

    def __init__(self, messages, fields):
        self.messages = list(messages)
        self.fields = list(fields)
        super().__init__('\n'.join(self.messages))


class LibraryTargetBlocked(ValueError):
    """A library's asset generator (its assets.json "generate" job with "target": true) has
    no checked evidence for this target: modassets' TargetAssetError, which mod.py reports
    as the dependent mods' target-input refusal."""

    def __init__(self, library, message):
        super().__init__(f'library {library}: {message}')
        self.library, self.reason = library, message


class UndefinedSymbols(ValueError):
    """Names the link cannot resolve, with the units that reference them.

    `names` is every unresolved name (not just the linker's first), `owners` maps each
    name to the mod or library (`lib-NAME`) that imports it."""

    def __init__(self, message, names, owners):
        self.names = list(names)
        self.owners = dict(owners)
        super().__init__(message)


def toolchain_modules():
    """The CPU profile's compiler, verified per tool, and mod.py's record planner."""
    from decomp.tools import build_cpu
    from decomp.tools import build_toolchain
    from decomp.tools import mod
    return build_cpu, build_toolchain, mod


def _run(command, cwd):
    result = subprocess.run([str(part) for part in command], cwd=cwd, capture_output=True, text=True,
                            env={'PATH': '/usr/bin:/bin', 'LC_ALL': 'C', 'SOURCE_DATE_EPOCH': '0'})
    if result.returncode:
        raise ValueError(f'{Path(command[0]).name} failed:\n{result.stderr.strip()}')
    return result.stdout


FPU_INSTRUCTION = re.compile(r'^\s+([0-9a-f]+):\s+(?:[0-9a-f]{8}|[0-9a-f]{4}\s+[0-9a-f]{4})\s+(v[a-z]\w*(?:\.\w+)*)\b', re.M)


def mapping_runs(elf_bytes):
    """[(start, end, kind)] for each run of an executable section that a `$a`, `$t` or `$d`
    mapping symbol opens: kind is 'a' (ARM code), 't' (Thumb code) or 'd' (data)."""
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(io.BytesIO(elf_bytes))
    table = elf.get_section_by_name('.symtab')
    marks = {}
    for symbol in (table.iter_symbols() if table else ()):
        name, index = symbol.name, symbol['st_shndx']
        if isinstance(index, int) and name[:2] in ('$a', '$t', '$d') and name[2:3] in ('', '.'):
            marks.setdefault(index, []).append((symbol['st_value'], name[1]))
    runs = []
    for index, rows in marks.items():
        section = elf.get_section(index)
        if section['sh_flags'] & 0x6 != 0x6:    # SHF_ALLOC | SHF_EXECINSTR: only code sections
            continue
        end = section['sh_addr'] + section['sh_size']
        # At one address an instruction mark wins over a data mark, so a check never skips code.
        rows.sort(key=lambda row: (row[0], row[1] != 'd'))
        for position, (address, kind) in enumerate(rows):
            following = rows[position + 1][0] if position + 1 < len(rows) else end
            if following > address:
                runs.append((address, following, kind))
    return sorted(runs)


def data_spans(elf_bytes):
    """[start, end) spans the `$d` mapping symbols mark as data inside executable sections.

    objdump 2.29 applies them in `.text` but can decode a literal pool in a second executable
    section as instructions (the float 0x7f7fffff reads as a Thumb `vcvt`)."""
    return [(start, end) for start, end, kind in mapping_runs(elf_bytes) if kind == 'd']


def thumb_runs(elf_bytes):
    """[(start, end)] of the runs a `$t` mapping symbol marks as Thumb code."""
    return [(start, end) for start, end, kind in mapping_runs(elf_bytes) if kind == 't']


def fpu_instructions(objdump, elf_path):
    """[(function, address, mnemonic)] for every VFP or NEON instruction in a linked ELF.

    objdump 2.29 can lose the Thumb state inside a second executable section and decode the
    code after a 32-bit instruction as ARM (a `cmp`/`ble` pair reads as `vldrle`). The mapping
    symbols say which runs are Thumb, so a hit inside one is decoded again from the start of
    its run as Thumb and kept only when the instruction is still an FPU instruction there."""
    from bisect import bisect_right
    elf_bytes = Path(elf_path).read_bytes()
    spans = data_spans(elf_bytes)
    starts = [start for start, _ in spans]
    runs = thumb_runs(elf_bytes)
    run_starts = [start for start, _ in runs]

    def data(address):
        index = bisect_right(starts, address) - 1
        return index >= 0 and address < spans[index][1]

    def thumb_confirmed(address):
        """False only when `address` lies in a Thumb run and no FPU instruction is decoded there."""
        index = bisect_right(run_starts, address) - 1
        if index < 0 or address >= runs[index][1]:
            return True
        listing = _run([objdump, '-d', '-M', 'force-thumb', f'--start-address={runs[index][0]:#x}',
                        f'--stop-address={address + 4:#x}', str(elf_path)], Path(elf_path).parent)
        return any((match := FPU_INSTRUCTION.match(line)) and int(match.group(1), 16) == address
                   for line in listing.splitlines())

    found, function = [], None
    for line in _run([objdump, '-d', str(elf_path)], Path(elf_path).parent).splitlines():
        if match := re.match(r'^[0-9a-f]+ <(.*)>:$', line):
            function = match.group(1)
        elif (match := FPU_INSTRUCTION.match(line)) and not data(int(match.group(1), 16)):
            if thumb_confirmed(int(match.group(1), 16)):
                found.append((function, int(match.group(1), 16), match.group(2)))
    return found


def linker_stubs(elf_bytes):
    """Names of linker-generated branch stubs (long-branch veneers, interworking stubs).

    GNU ld places them inside .text, beyond the linker script's .unexpected check, and a stub for
    `b symbol + addend` keeps the addend, landing inside the stub instead of at the target."""
    from elftools.elf.elffile import ELFFile
    table = ELFFile(io.BytesIO(elf_bytes)).get_section_by_name('.symtab')
    return sorted(symbol.name for symbol in (table.iter_symbols() if table else ())
                  if symbol.name.endswith(('_veneer', '_from_arm', '_from_thumb')))


def icon_names(objects):
    """Names of the icon records (sections `.xpp.icons.NAME`) in the compiled objects, sorted."""
    from elftools.elf.elffile import ELFFile
    names = set()
    for obj in objects:
        with open(obj, 'rb') as stream:
            names.update(section.name[len(ICON_SECTION):] for section in ELFFile(stream).iter_sections()
                         if section.name.startswith(ICON_SECTION))
    return sorted(names)


def linker_script(address, size, icons=(), late_start_symbols=('xpp_settings_late_start',), ranges='',
                  data_region=None, data_region_writable=False, data_bss=False, zero_shared=(),
                  thumb_entries=None, code_rodata=(), code_reserve=0, probe_data_size=False, bulk_region=None,
                  extension_bytes=0, extension_region=None, declarations_in_data=False, icon_id_aliases=(),
                  hook_entries=(), cold_objects=(), text_region=None, text_objects=(), bulk_retained=False,
                  cold_in_data=False, data_text_objects=()):
    """data_region: (address, size) of the target's data-only region. Ordinary
    read-only inputs listed in code_rodata stay in .rodata with the declarations.
    declarations_in_data places immutable menu, event and work declarations and the icon
    vectors in the data region. The icon table stays with the code because its slots are
    writable at run time.
    probe_data_size relaxes the data bound for an intermediate packing link.
    data_region_writable: the data region is qualified writable RAM (`"writable"` on its
    `card_regions` entry), so `.data`, `.x70mod.shared` and `.bss` link there too and the
    executable region holds only code and the declaration tables.
    data_bss: a data region that is not writable also takes zero-initialized `.bss` storage.
    zero_shared: (object path, section name) pairs verified to contain only zeros and no
    relocations. Claim these inputs in the zero-filled data region before the shared wildcard.
    bulk_region: (address, size) of the target's bulk zero region, which takes the
    `.x70mod.data_region_bulk` sections as NOLOAD storage the SD card does not carry; without
    one they link beside the other zero-initialized storage.
    bulk_retained: stock never writes the bulk region once the mods start (`"retained"` on its
    `card_regions` entry), so it also takes the `.x70mod.data_region_late` sections, which
    otherwise link with the persist buffers.
    extension_bytes: reserve an executable tail for the on-demand loader.
    extension_region: optional disjoint extent containing the resident writable
    sections followed by the executable tail.
    text_region: (address, size) of a second executable region (`card_text_region`); the
    `.text` of text_objects (object paths) links there, the rest of their sections do not.
    cold_in_data: link the cold text into the data region after its read-only
    part (before its zero storage), instead of the extension extent. Only for
    a data region the target marks executable; every other placement is kept.
    data_text_objects: link these files' text as ordinary `.x70mod.data_text`
    after the cold text (or after the read-only part) and before the zero
    storage; hot code calls it directly. Only for an executable data region
    (the caller refuses other targets)."""
    if data_region_writable and data_region is None:
        raise ValueError('a writable data region needs the data region')
    if zero_shared and (data_region is None or data_region_writable):
        raise ValueError('zero shared inputs need a separate zero-filled data section')
    if cold_objects and extension_region is None and not cold_in_data:
        raise ValueError('cold text needs a separate executable extent')
    if text_objects and text_region is None:
        raise ValueError('text region objects need a text region')
    if text_objects and set(text_objects) & set(cold_objects):
        raise ValueError('an object cannot be cold text and text region text')
    if cold_in_data and data_region is None:
        raise ValueError('cold text in the data region needs the data region')
    if data_text_objects and data_region is None:
        raise ValueError('data text needs an executable data region')
    if data_text_objects and set(data_text_objects) & set(cold_objects):
        raise ValueError('a source cannot be both cold text and data text')
    if (code_rodata or declarations_in_data) and data_region is None:
        raise ValueError('read-only placement needs a separate data region')
    extension_address, extension_size = extension_region or (address, size)
    extension_end = extension_address + extension_size
    extension_start = extension_end - extension_bytes
    if extension_bytes and (not 0 < extension_bytes < extension_size
                            or extension_start % 64 or extension_end % 64):
        raise ValueError('invalid executable extension reservation')
    region_end = address + size - (0 if extension_region else extension_bytes)
    extension = (f'\n  __xpp_extension_start = {extension_start:#x};'
                 f'\n  __xpp_extension_end = {extension_end:#x};') if extension_bytes or extension_region else ''
    late_start = ' || '.join(f'DEFINED({name})' for name in late_start_symbols)
    data_input = f'*({DATA_REGION_SECTION} {DATA_REGION_SECTION}.*)'
    zero_input = f'*({DATA_REGION_ZERO_SECTION} {DATA_REGION_ZERO_SECTION}.*)'
    if zero_shared:
        zero_input += ' ' + ' '.join(f'{json.dumps(path)}({name})' for path, name in zero_shared)
    declarations = '''__xpp_menu_entries_start = .; KEEP(*(SORT_BY_NAME(.xpp.menu_entries.*))) __xpp_menu_entries_end = .;
        __xpp_settings_files_start = .; KEEP(*(SORT_BY_NAME(.xpp.settings_files.*))) __xpp_settings_files_end = .;
        __xpp_late_start_start = .; KEEP(*(SORT_BY_NAME(.xpp.late_start.*))) __xpp_late_start_end = .;
        . = ALIGN(4); __x70_stock_display_filters_start = .; KEEP(*(SORT_BY_NAME(.x70mod.stock_display_filters.*))) __x70_stock_display_filters_end = .;
        . = ALIGN(4); __x70_menu_items_start = .; KEEP(*(.x70mod.menu_items)) __x70_menu_items_end = .;
        __x70_menu_settings_start = .; KEEP(*(.x70mod.menu_settings)) __x70_menu_settings_end = .;
        . = ALIGN(4); __fm_feature_registry_start = .; KEEP(*(.fm.feature_registry)) __fm_feature_registry_end = .;
        . = ALIGN(4); __xpp_stock_rows_start = .; KEEP(*(SORT_BY_NAME(.xpp.stock_rows.*))) __xpp_stock_rows_end = .;
        __xpp_stock_lists_start = .; KEEP(*(SORT_BY_NAME(.xpp.stock_lists.*))) __xpp_stock_lists_end = .;
        __xpp_menu_rows_start = .; KEEP(*(SORT_BY_NAME(.xpp.menu_rows.*))) __xpp_menu_rows_end = .;'''
    # The icon records stay in the executable region even with declarations_in_data: an
    # XPP_ICON_SLOT record is filled at run time (the data region holds initialized read-only
    # data only) and stock reads the records as one contiguous table. The vector payloads follow
    # the table and are reached by pointer only, so they can live in the data region.
    icon_table = '''. = ALIGN(4); KEEP(*(.xpp.icons_head)) __xpp_icons_start = .;
        KEEP(*(SORT_BY_NAME(.xpp.icons.*))) __xpp_icons_end = .;
        . = . + (DEFINED(__xpp_icon_max_count) ? ((__xpp_icon_max_count * __xpp_icon_record_size > (__xpp_icons_end - __xpp_icons_start)) ? (__xpp_icon_max_count * __xpp_icon_record_size - (__xpp_icons_end - __xpp_icons_start)) : 0) : 0);'''
    icon_vectors = '*(.xpp.icon_vectors.*)'
    code_declarations = declarations + ' ' + icon_table + ' ' + icon_vectors
    if declarations_in_data:
        data_input = ranges + ' ' + declarations + ' ' + icon_vectors + ' ' + data_input
        code_declarations = icon_table
        ranges = ''
    bss_input = '*(.bss .bss.* COMMON)'
    rodata_input = '*(.rodata .rodata.*)'
    code_rodata_input = f'*({CODE_RODATA_SECTION} {CODE_RODATA_SECTION}.*)'   # X70_CODE_RODATA tables stay in code
    # X70_SHARED state: data both cores (or a stock task) touch. On X70 this section links at the
    # uncached alias 0x40000000|address; X-T20 2.11 maps that alias normal-uncached but READ-ONLY
    # (camera MMU first-level table), so it links at the plain address.
    if bulk_retained and bulk_region is None:
        raise ValueError('a retained bulk region needs the bulk region')
    late = f'{LATE_REGION_SECTION} {LATE_REGION_SECTION}.*'
    bulk_input = f'*({BULK_REGION_SECTION} {BULK_REGION_SECTION}.*{" " + late if bulk_retained else ""})'
    persist_input = f'*({PERSIST_REGION_SECTION} {PERSIST_REGION_SECTION}.*{"" if bulk_retained else " " + late})'
    zero_bss = zero_input + ' ' if data_region is None else ''
    if bulk_region is None:
        # No bulk region: bulk, persist and late buffers are ordinary zeroed storage, linked together.
        bulk_input = (f'*({BULK_REGION_SECTION} {BULK_REGION_SECTION}.* {PERSIST_REGION_SECTION} '
                      f'{PERSIST_REGION_SECTION}.* {late})')
        zero_input = bulk_input + ' ' + zero_input
        zero_bss = bulk_input + ' ' + zero_bss if data_region is None else ''
    else:
        # A bulk region is DRAM stock may reuse: persist buffers stay in the card-loaded data region,
        # and so do late buffers unless stock never writes the region once the mods start.
        # The stock choices' generated JSON decoder, the largest, fills and reads its token list and candidate within
        # one call (lib/settings/generate.py names them).
        bulk_input += ' *stock_choice_storage_profiles.generated.o(.bss.tokens .bss.tokens.* .bss.candidate .bss.candidate.*)'
        zero_input = persist_input + ' ' + zero_input
        zero_bss = persist_input + ' ' + zero_bss if data_region is None else ''
    if data_bss and data_region is not None and not data_region_writable:
        zero_input += ' ' + bss_input
        bss_input = ''
    writable = ('.data : { *(.data .data.*) }'
                '\n  .x70mod.shared : { *(.x70mod.shared .x70mod.shared.* .x70mod.memory_places) . = ALIGN(32); }'
                f'\n  .bss : {{ {bss_input} {zero_bss}. = ALIGN(4); }}')
    code_writable = '' if data_region_writable or extension_region else '\n  ' + writable
    extension_storage = ''
    extension_assert = ''
    if extension_region:
        extension_storage = (f'\n  . = {extension_address:#x};'
                             + '\n  ' + writable
                             + '\n  __xpp_extension_storage_end = .;')
        extension_assert = ('\nASSERT(__xpp_extension_storage_end <= __xpp_extension_start, '
                            '"mod storage overlaps extension tail");')
    if data_region is None:
        rodata_data, data_assert = data_input + ' ' + rodata_input, ''
        data_section = ('\n  __x70mod_data_region_start = 0; __x70mod_data_region_end = 0;   /* none: an empty range */'
                        '\n  __x70mod_data_region_limit = 0; __x70mod_data_region_ro_end = 0;')
    else:
        data_address, data_size = data_region
        rodata_data = ' '.join(f'{json.dumps(path)}({name})' for path, name in code_rodata)
        data_section = (f"\n  {DATA_REGION_SECTION} {data_address:#x} : {{ __x70mod_data_region_start = .; "
                        f"{data_input} {rodata_input} . = ALIGN(4); __x70mod_data_region_ro_end = .; }}")
        cold_data_end = '__x70mod_data_region_ro_end'
        if cold_in_data and cold_objects:
            cold_files = [json.dumps(path) for path in cold_objects]
            cold_inputs = ' '.join(f'{path}(.text .text.*)' for path in cold_files)
            data_section += (f'\n  .x70mod.cold_text : {{ {cold_inputs} . = ALIGN(4); }}'
                             '\n  __xpp_cold_text_end = .;')
            cold_data_end = '__xpp_cold_text_end'
        if data_text_objects:
            data_files = [json.dumps(path) for path in data_text_objects]
            data_inputs = ' '.join(f'{path}(.text .text.*)' for path in data_files)
            data_section += (f'\n  {DATA_TEXT_SECTION} : {{ __xpp_data_text_start = .; {data_inputs} . = ALIGN(4); }}'
                             '\n  __xpp_data_text_end = .;')
            cold_data_end = '__xpp_data_text_end'
        if data_region_writable:
            # Empty output sections are dropped and take no address, so set the location counter.
            data_section += f'\n  . = {cold_data_end};\n  ' + writable
            zero_at = ''
        else:
            zero_at = f' {cold_data_end}'
        data_section += (f"\n  {DATA_REGION_ZERO_SECTION}{zero_at} : {{ {zero_input} . = ALIGN(4); "
                         f"__x70mod_data_region_end = .; }}")
        data_section += f"\n  __x70mod_data_region_limit = {data_address + data_size:#x};   /* the region's end, as the target declares it */"
        data_assert = '' if probe_data_size else (
            f'\nASSERT(__x70mod_data_region_end <= {data_address + data_size:#x}, "mod data region overflow");')
        if cold_in_data and cold_objects and not probe_data_size:
            data_assert += (f'\nASSERT(__xpp_cold_text_end <= {data_address + data_size:#x}, '
                            '"cold text overlaps data region end");')
        if data_text_objects and not probe_data_size:
            data_assert += (f'\nASSERT(__xpp_data_text_end <= {data_address + data_size:#x}, '
                            '"data text overlaps data region end");')
    if bulk_region is None:
        bulk_section = ('\n  __x70mod_bulk_region_start = 0; __x70mod_bulk_region_end = 0;   /* none: an empty range */'
                        '\n  __x70mod_bulk_region_limit = 0;')
    else:
        bulk_address, bulk_size = bulk_region
        bulk_section = (f"\n  {BULK_REGION_SECTION} {bulk_address:#x} (NOLOAD) : {{ __x70mod_bulk_region_start = .; "
                        f"{bulk_input} . = ALIGN(4); __x70mod_bulk_region_end = .; }}")
        bulk_section += f"\n  __x70mod_bulk_region_limit = {bulk_address + bulk_size:#x};"
        data_assert += (f'\nASSERT(__x70mod_bulk_region_end <= {bulk_address + bulk_size:#x}, '
                        f'"mod bulk region overflow");')
    data_section = bulk_section + data_section   # first: it claims its inputs before the .bss wildcard
    # An explicit input must be claimed before its wildcard, while the existing
    # shared-zero selectors must precede the writable section.
    first_data, last_data = (data_section, '') if zero_shared and not code_rodata else ('', data_section)
    middle_data = ''
    if zero_shared and code_rodata:
        middle_data = ('\n  __xpp_code_rodata_end = .;' + data_section
                       + '\n  . = __xpp_code_rodata_end;')
        last_data = ''
    def veneer_table(name, entries):
        words = ' '.join(f'LONG(0xe51ff004) LONG({entry:#x})' for entry in entries)
        return f' . = ALIGN(4); __xpp_{name}_start = .; {words} __xpp_{name}_end = .;'

    veneers = ''
    if thumb_entries is not None:
        veneers = veneer_table('stock_veneers', thumb_entries)
        if extension_region:
            # Callback pointers can reach the second extent. Patched stock
            # branch instructions keep their compact table in direct reach.
            storage = f'\n  .xpp.stock_veneers {extension_address:#x} (READONLY) : {{{veneers}}}'
            extension_storage = (storage + '\n  ' + writable
                                 + '\n  __xpp_extension_storage_end = .;')
            veneers = veneer_table('hook_veneers', hook_entries)
    if extension_region:
        # The exclusive end can coincide with the first cold function.
        extension_storage += ('\n  __xpp_extension_storage_start = ABSOLUTE(ADDR(.data));'
                              '\n  __xpp_extension_storage_size = '
                              'ABSOLUTE(__xpp_extension_storage_end - __xpp_extension_storage_start);')
    hot_text = '*(.text .text.*)'
    if cold_objects or text_objects or data_text_objects:
        excluded = f'EXCLUDE_FILE ({" ".join(json.dumps(path) for path in (*cold_objects, *text_objects, *data_text_objects))})'
        hot_text = f'*({excluded} .text {excluded} .text.*)'
    if cold_objects and not cold_in_data:
        files = [json.dumps(path) for path in cold_objects]
        cold_text = ' '.join(f'{path}(.text .text.*)' for path in files)
        extension_storage += (f'\n  .x70mod.cold_text : {{ {cold_text} . = ALIGN(4); }}'
                              '\n  __xpp_cold_text_end = .;')
        extension_assert += ('\nASSERT(__xpp_cold_text_end <= __xpp_extension_start, '
                             '"cold text overlaps extension tail");')
    if text_region is None:
        text_section = ('\n  __x70mod_text_region_start = 0; __x70mod_text_region_end = 0;   /* none: an empty range */')
        text_assert = ''
    else:
        text_address, text_size = text_region
        # The entry chains match `.text` first, so they stay in the primary region.
        moved = ' '.join(f'{json.dumps(path)}(.text .text.*)' for path in text_objects)
        text_section = (f'\n  {TEXT_REGION_SECTION} {text_address:#x} : {{ __x70mod_text_region_start = .; {moved} '
                        f'. = ALIGN(4); __x70mod_text_region_end = .; }}')
        text_assert = (f'\nASSERT(__x70mod_text_region_end <= {text_address + text_size:#x}, '
                       f'"mod text region overflow");')
    ids = ''.join(f"\n  {name}__xpp_icon_id = __xpp_icon_id_base + ({name} - __xpp_icons_start) / __xpp_icon_record_size;"
                  for name in icons)
    ids += ''.join(f'\n  {alias}__xpp_icon_id = {name}__xpp_icon_id;'
                   for alias, name in icon_id_aliases)
    icon_limit = ('\nASSERT(DEFINED(__xpp_icon_max_count) ? '
                  '(__xpp_icons_count <= __xpp_icon_max_count) : 1, '
                  '"mod icon count exceeds the target reservation")')
    return f"""ENTRY(__x70mod_region_start)
SECTIONS {{{first_data}
  . = {address:#x};   /* sections after an empty .text still start here */
  /* Entry chains resume stock with direct branches. Keep both thunks in range. */
  .text : {{ __x70mod_region_start = .;{veneers} *(.text.xpp.entry_chain) {hot_text} }}
  .rodata : {{ {code_declarations} {code_rodata_input} {ranges} {rodata_data} __x70mod_rodata_end = .; }}{middle_data}
  ASSERT(__xpp_late_start_start == __xpp_late_start_end || {late_start},
         "XPP_LATE_START functions need lib/xpp-settings"){code_writable}
  __x70mod_region_end = MAX(., __x70mod_region_start);   /* empty output sections sit at 0 */{text_section}{extension}{extension_storage}
  __xpp_icons_count = DEFINED(__xpp_icon_record_size) ? (__xpp_icons_end - __xpp_icons_start) / __xpp_icon_record_size : 0;{ids}{icon_limit}{last_data}
  .x70mod.hooks 0x7f000000 : {{ KEEP(*(.x70mod.hooks)) }}
  .x70mod.strings : {{ KEEP(*(.x70mod.strings)) }}
  .x70mod.hook_phases 0 (INFO) : {{ KEEP(*(.x70mod.hook_phases)) }}
  .x70mod.memory_plan 0 (INFO) : {{ KEEP(*(.x70mod.memory_plan)) }}
  .x70mod.tool_entries 0 (INFO) : {{ KEEP(*(.x70mod.tool_entries)) }}   /* X70_TOOL_ENTRY roots, never loaded */
  .x70mod.walkthrough_owner_layout 0 (INFO) : {{ KEEP(*(.x70mod.walkthrough_owner_layout)) }}
  .xpp.menu_walkthrough_layout 0 (INFO) : {{ KEEP(*(.xpp.menu_walkthrough_layout)) }}
  .x70mod.walkthrough_choice_keys 0 (INFO) : {{ KEEP(*(.x70mod.walkthrough_choice_keys)) }}
  .xpp.menu_capacity_layout 0 (INFO) : {{ KEEP(*(.xpp.menu_capacity_layout)) }}
  .unexpected : {{ *(.glue_7*) *(.vfp11_veneer) *(.v4_bx) *(.iplt) *(.rel.iplt) *(.igot.plt) *(.got*) }}
  /DISCARD/ : {{ *(.comment) *(.note.GNU-stack) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) *(.debug_*) *(.x70mod.stack_recursion) *(.x70mod.stack_task) }}
}}
ASSERT(SIZEOF(.unexpected) == 0, "unexpected linker stubs or GOT");
ASSERT(!DEFINED(FM_StockDisplay_draw) || DEFINED(FM_StockDisplay_stock),
       "lib/stock-display's filter table has no stock entry: wire the platform's stock-display library");
ASSERT(__x70mod_region_end <= {region_end - code_reserve:#x}, "mod region overflow");{text_assert}{extension_assert}{data_assert}
"""


MOD_SECTION_KEYS = mod_package_layout.A7_MOD_KEYS
# A library's per-target override may also add compiler arguments (one body's far calls into stock).
LIBRARY_TARGET_OVERRIDE_KEYS = mod_package_layout.A7_SECTION_KEYS | {'compile_flags'}


def _text_sources(selection, sources, owner, key):
    """Resolve the selected source names for `key`, or opt in the entire compilation unit."""
    selected = selection.get(key, [])
    if selected is True:
        return tuple(sources)
    if (not isinstance(selected, list)
            or any(not isinstance(path, str) or path not in sources for path in selected)
            or len(selected) != len(set(selected))):
        raise ValueError(f'{owner}: {key} must list distinct compiled source paths or be true')
    return tuple(selected)


def cold_text_sources(selection, sources, owner):
    """Resolve the selected source names, or opt in the entire compilation unit."""
    return _text_sources(selection, sources, owner, 'cold_text_sources')


def data_text_sources(selection, sources, owner):
    """Resolve the data-text source names, or opt in the entire compilation unit."""
    return _text_sources(selection, sources, owner, 'data_text_sources')


def require_executable_data_region(target, chosen):
    """The data region `chosen` names, refusing data text outside an executable one."""
    data = card_data_region(target, chosen)
    if data is None or not data.get('executable'):
        raise ValueError(f"{target['firmware']} region {chosen['name']} "
                         'has no executable data region for data_text_sources')
    return data


def check_data_text_entries(records, boot_inits, data_text_range):
    """Refuse hook records and boot subscribers that enter data text directly.

    Data text is ordinary code: hot code may call it, but no stock hook word, IRQ
    vector word or boot-event handler may branch into it, because those entries
    can run before the boot memory setup makes the region executable (and, for
    hooks, in the updater or JIG)."""
    if data_text_range is None:
        return
    low, high = data_text_range
    for record in records:
        value = record['value'] & ~1
        if low <= value < high:
            raise ValueError(f"{record['name']}: hook target {record['value']:#x} is in data text; "
                             'data text may only be entered by direct calls from mod code')
    for init in boot_inits:
        if low <= (init['address'] & ~1) < high:
            raise ValueError(f"{init['name']}: boot subscriber {init['event']} handler "
                             f"{init['address']:#x} is in data text; boot handlers stay in the code region")


def section_for_target(body, meta, target_name=None, *, owner=None):
    """A manifest's body section with its per-target override (<body>_targets).

    A per-target override names the body section keys that differ on one firmware
    (menu-order/xpp on x100f-212, lib/menu's audit on the X100F)."""
    try:
        return mod_library_dependencies.section_for_target(
            meta, body.section_keys[0], target_name,
            override_keys=LIBRARY_TARGET_OVERRIDE_KEYS)
    except mod_library_dependencies.SelectionError as error:
        raise ValueError(f'{owner or "manifest"}: {error}') from error


def mod_specification(body, spec, target_name=None):
    """A mod.json as this body builds it: the body's section object replaces the mod's "sources",
    "libs", "include", "audit", "requires_mods" and "extension", so a shared mod
    keeps its X70 menu glue and names the body's own. X70 builds never read these objects.

    The section's "target_sources" adds the sources listed for `target_name` after its
    "sources", as a library's does: code one body compiles and another replaces."""
    allowed = MOD_SECTION_KEYS
    section = body.section(spec)
    if section:
        unknown = sorted(set(section) - allowed)
        if unknown:
            key = next(key for key in body.section_keys if spec.get(key) is not None)
            raise ValueError(f'{spec["name"]}: unknown "{key}" keys ' + ', '.join(unknown))
        if 'bitmap_assets' in section and type(section['bitmap_assets']) is not bool:
            raise ValueError(f'{spec["name"]}: bitmap_assets must be boolean')
    try:
        selected = mod_library_dependencies.section_for_target(
            spec, body.section_keys[0], target_name, override_keys=allowed)
    except mod_library_dependencies.SelectionError as error:
        raise ValueError(f'{spec["name"]}: {error}') from error
    selected_spec = {**spec, **selected}
    if 'target_sources' in selected:
        mapping = selected['target_sources']
        if not isinstance(mapping, dict) or any(
                not isinstance(names, list) or any(not isinstance(n, str) or not n for n in names)
                or len(set(names)) != len(names) for names in mapping.values()):
            raise ValueError(f'{spec["name"]}: target_sources must map targets to unique source names')
        selected_spec['sources'] = [*selected_spec.get('sources', ()), *mapping.get(target_name, ())]
    # An X-Processor Pro image links the shared code directly and has no loadable extension, so its
    # section says "extension": null; the merge above cannot remove the mod's key.
    if selected.get('extension', 1) is None:
        selected_spec.pop('extension', None)
    return selected_spec


def resolve_libraries(body, specs, target_name=None, *, library_root=None):
    """{name: library} for the "libs" of the mod specs and their own "libs", dependencies
    first. A library is decomp/mods/lib/NAME/lib.json, as for X70 builds (decomp/tools/mod.py):
    "sources" compiled once per build however many mods list it, include/ added to the include
    path of every mod or library that lists it (directly or through a dependency).

    A body may override a library's "sources" and "libs" in its section object ("xpp", or
    "xp4" first on X-Processor 4; the same place the target's stock names live): a body whose stock calls differ, or a
    library whose shared code is X70-dispatch-specific, names only what it compiles there.
    X70 builds never read these objects, so their objects stay as they are. A library's
    section audit.stock_reads is inherited in its own data-object scope; no mode,
    write permission or exception can be supplied by a library.

    A library adds its "target_libs" entry for `target_name` to its dependencies, as mod.py
    selects them: the body section's "target_libs" when it has one (these come first, so the
    body's own library precedes the shared ones), else the library's own when the section gives
    no dependency list; with no entry for this
    target the build is refused (`LibraryTargetBlocked`). Without a target name the
    selection is skipped.

    The build target's wiring profile can replace a library's sources or
    dependencies. A declared interface adds the implementation selected by its top-level
    "soc_libs" for this processor, keeping its shared "libs". Legacy family
    dependency lists replace top-level platform maps.

    The section's "target_sources" adds the sources listed for `target_name` after its
    "sources": code one body compiles and another replaces (lib/films' card films)."""
    root = Path(library_root or LIBS).resolve()
    resolved = {}
    headers = mod_package_layout.PublicHeaders(root)
    wiring = mod_library_dependencies.wiring_for_target(root.parent, target_name)

    def visit(name, chain=()):
        if name in chain:
            raise ValueError('library dependency cycle: ' + ' -> '.join((*chain, name)))
        if name in resolved:
            return
        path = root / name / 'lib.json'
        if not path.is_file():
            raise ValueError(f'unknown library {name}: no {path}')
        meta = mod_package_layout.read_manifest(path, root.parent)
        layout = not mod_package_layout.selection_keys(meta)
        directory = path.parent
        section = section_for_target(body, meta, target_name, owner=f'library {name}')
        if name in wiring.sources:
            units = [directory / source for source in wiring.sources[name]]
        else:
            units = mod_package_layout.admitted_sources(directory, "arm32", meta, section)
            try:
                units.extend(mod_package_layout.soc_sources(directory, meta, body.section_keys[0], selected=units))
            except ValueError as error:
                raise ValueError(f'library {name}: {error}') from error
            units.extend(directory / source for source in section.get("target_sources", {}).get(target_name, ()))
        sources = [source.relative_to(directory).as_posix() for source in units]
        private = mod_package_layout.private_include_dirs(directory, meta)
        wired = wiring.libs.get(name)
        base_libs = wired if wired is not None else (
            meta.get("libs") if meta.get("layer") == "interface" else section.get("libs", meta.get("libs"))
        )
        if base_libs is None:
            base_libs = headers.dependencies(directory, units, "arm32", private_includes=private)
        audit = section.get('audit', {})
        if not isinstance(audit, dict) or set(audit) - {'stock_reads', 'persistent_writes'}:
            raise ValueError(f'library {name}: audit supports only stock_reads and persistent_writes')
        generation = body.section_keys[0]
        try:
            dependencies = wired if wired is not None else mod_library_dependencies.dependencies(
                meta, generation=generation, target_name=target_name, base_libs=base_libs)
        except mod_library_dependencies.MissingSelection as error:
            raise LibraryTargetBlocked(name, str(error)) from error
        except mod_library_dependencies.SelectionError as error:
            raise ValueError(f'library {name}: {error}') from error
        if wired is not None:
            # The wiring package's list replaces the library's own, then the library's target_libs follow.
            chosen = mod_library_dependencies.selection(meta, "target_libs", target_name, allow_empty=True)
            dependencies = list(dict.fromkeys([*wired, *chosen]))
        for dependency in dependencies:
            visit(dependency, (*chain, name))
        # A library's interface for this body: its section "include" directory when the
        # body's declarations differ from the shared headers, else include/.
        extra_includes = section.get('include_dirs', meta.get('include_dirs', []))
        if (not isinstance(extra_includes, list) or
                any(not isinstance(directory, str) or not directory or Path(directory).is_absolute()
                    for directory in extra_includes)):
            raise ValueError(f'library {name}: include_dirs must be relative directory names')
        extra_include_paths = [root / name / directory for directory in extra_includes]
        if any(not path.is_dir() for path in extra_include_paths):
            raise ValueError(f'library {name}: include_dirs must name existing directories')
        compile_flags = section.get('compile_flags', meta.get('compile_flags', []))
        if not isinstance(compile_flags, list) or any(not isinstance(flag, str) or not flag
                                                      for flag in compile_flags):
            raise ValueError(f'library {name}: compile_flags must be a list of compiler arguments')
        if layout:
            # A pure library keeps its CPU options in arch/arm32/flags (package rule 7), as
            # mod.architecture_flags reads them for the other builders.
            arch_flags = root / name / 'arch' / 'arm32' / 'flags'
            compile_flags = [*shlex.split(meta.get('flags', '')), *compile_flags,
                             *(shlex.split(arch_flags.read_text()) if arch_flags.is_file() else ())]
        arm_fast_path = section.get('arm_fast_path', False)
        if type(arm_fast_path) is not bool:
            raise ValueError(f'library {name}: arm_fast_path must be boolean')
        arm_o2 = section.get('arm_o2', False)
        if type(arm_o2) is not bool:
            raise ValueError(f'library {name}: arm_o2 must be boolean')
        providers = ([dep for dep in dependencies if dep.startswith(name + "/")] if wired is not None and (layout or meta.get("layer") == "interface")
                     else [] if layout
                     else [dep for dep in dependencies if dep not in base_libs and dep.startswith(name + "/")])
        try:
            mod_library_dependencies.check_provider(meta, providers, target_name)
        except mod_library_dependencies.MissingSelection as error:
            raise LibraryTargetBlocked(name, str(error)) from error
        resolved[name] = dict(name=name, sources=sources, directory=root / name, providers=providers,
                              libs=dependencies, interface=root / name / section.get('include', 'include'),
                              extra_includes=extra_include_paths,
                              private_includes=private,
                              compile_flags=compile_flags, arm_fast_path=arm_fast_path, arm_o2=arm_o2,
                              audit=audit, cold_text_sources=cold_text_sources({**meta, **section}, sources, name),
                              data_text_sources=data_text_sources(
                                  {**meta, **section, **({'data_text_sources': wiring.data_text_sources[name]}
                                                         if name in wiring.data_text_sources else {})},
                                  sources, name))
        resolved[name]['includes'] = closure(resolved, [*dependencies, name])

    for spec in specs:
        for name in spec.get('libs', []):
            visit(name)
    return resolved


_INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]', re.M)


def require_providers(libraries, names, sources, target_name):
    """A mod that calls a platform service needs the service's provider on this target, as the
    AArch64 backend requires (mod_aarch64). `names` are the libraries the mod lists or infers,
    `libraries` their resolution (resolve_libraries) and `sources` the mod's own source files.
    An interface with platform parts, no sources of its own and none selected for the target
    refuses the mod (`LibraryTargetBlocked`) when one of those sources includes its header, so an
    image build leaves the mod out instead of failing its link. A listed interface whose header
    no source includes is not called there, and transitive includes can be types alone."""
    included = {Path(header).name for source in sources if Path(source).is_file()
                for header in _INCLUDE.findall(Path(source).read_text(errors='replace'))}
    for name in names:
        library = libraries.get(name)
        if (library is None or library['sources']
                or any(dep.startswith(name + '/') for dep in library['libs'])):
            continue
        if not included & {path.name for path in library['interface'].glob('*.h')}:
            continue
        meta = json.loads((library['directory'] / 'lib.json').read_text())
        if meta.get('layer') != 'interface':
            continue
        if any(json.loads(path.read_text()).get('layer') == 'implementation'
               for path in library['directory'].glob('*/lib.json')):
            raise LibraryTargetBlocked(name, f'no provider is selected for {target_name}')


def inherit_library_stock_reads(audited, libraries, linked, target, defined_by, symbols,
                                *, discarded=None):
    """Exact reader pairs owned by each linked library, validated in its own scope.

    This never inherits modes, writes or exceptions. In particular, a library
    cannot use a symbol defined by its consumer to authorize a stock read.
    Explicit mod declarations and repeated dependency paths are deduplicated.
    """
    from tools.sd_boot.xpp_mods import resolve_audit
    reads = list(audited['stock_reads'])
    key = lambda row: (row['data_start'], row['data_end'], row['reader_address'])
    seen = {key(row) for row in reads}
    for name in linked:
        declaration = libraries[name].get('audit', {})
        if not isinstance(declaration, dict):
            raise ValueError(f'library {name}: audit must be an object')
        # A library's persistent-write declaration is resolved by `library_audit`; reads are
        # inherited per consumer, writes are not.
        declaration = {field: value for field, value in declaration.items() if field == 'stock_reads'}
        if not declaration:
            continue
        owner = 'lib-' + name
        defined = {}
        for dependency in library_closure(libraries, [name]):
            defined.update(defined_by.get('lib-' + dependency, {}))
        resolved = resolve_audit(dict(name=owner, audit=declaration), target, {},
                                 defined, symbols, discarded=discarded)
        for row in resolved['stock_reads']:
            if key(row) not in seen:
                seen.add(key(row))
                reads.append(row)
    return {**audited, 'stock_reads': reads}


def library_closure(libraries, names):
    """The named libraries and their dependencies, by name."""
    result, pending = [], list(names)
    while pending:
        name = pending.pop()
        if name in result or name not in libraries:
            continue
        result.append(name)
        pending.extend(libraries[name].get('libs', []))
    return result


def closure(libraries, names):
    """Include directories of the named libraries and their dependencies."""
    result = []
    for name in names:
        for path in [*(libraries[name]['includes'] if 'includes' in libraries[name] else []),
                     libraries[name].get('interface', LIBS / name / 'include'),
                     libraries[name].get('directory', LIBS / name) / 'include',
                     *libraries[name].get('extra_includes', [])]:
            if path.is_dir() and path not in result:
                result.append(path)
    return result


def generate_assets(directory, spec):
    """Run a mod's declared asset step (mod.json "assets": a script and its arguments).

    Ignored sources such as extracted stock artwork are produced here, before any
    source compiles, so every build of the mod writes them the same way."""
    command = spec.get('assets')
    if command is None:
        return
    if not (isinstance(command, list) and command and all(isinstance(a, str) for a in command)):
        raise ValueError(f'{spec["name"]}: "assets" must be a script and its arguments')
    result = subprocess.run([sys.executable, *command], cwd=directory, capture_output=True, text=True)
    if result.returncode:
        raise ValueError(f'{spec["name"]} asset step failed:\n{result.stderr.strip()}')


def generate_library_assets(body, libraries, target, work, selection):
    """{name: (gen directory, [generated .c/.S paths])} for the libraries whose shared
    sources compile here and that have an assets.json, generated as mod.py's
    `generate_mod_assets_batch` does (modassets, the explicit target, the selected mods).

    A target-aware generator writes the target's checked header or its stock fallback (for
    example lib/resources' bitmap_admission_target.h with no admission hooks), or refuses
    with `LibraryTargetBlocked`. A library whose section object names its own "sources" is
    skipped: those sources are this body's and include no X70-generated header. Its
    `"assets": true` keeps the generators (data a shared mod links, such as lib/framing's
    pictograms)."""
    from decomp.tools import modassets
    generated = {}
    for name in libraries:
        meta = json.loads((LIBS / name / 'lib.json').read_text())
        section = body.section(meta)
        if ('sources' in section and not section.get('assets')) or not (LIBS / name / 'assets.json').is_file():
            continue
        out = Path(work) / 'gen' / name
        try:
            result = modassets.generate(LIBS / name, out, python=sys.executable,
                                        target=target, selection=sorted(selection))
        except modassets.TargetAssetError as error:
            raise LibraryTargetBlocked(name, str(error)) from error
        except modassets.AssetError as error:
            raise ValueError(f'library {name}: {error}') from error
        generated[name] = (out, result['sources'] if result else [])
    return generated


def generate_mod_assets(body, specs, target, work, selection):
    """{mod name: (gen directory, [generated .c/.S paths])} for the mods with an assets.json
    (images, glyph tables, generators), generated by modassets as mod.py does for its mods.
    A mod built from its own sources for this body (a section object with "sources", or a
    port directory) has no X70 asset step to share and is skipped unless its directory holds
    assets.json. So is a mod whose assets.json declares "icons": modicons turns them into X70
    menu artwork records, and the X-T20 declares icons through lib/xpp-icons instead. A
    target-aware generator that refuses this body blocks the mod (`LibraryTargetBlocked`,
    reported under the mod's name)."""
    from decomp.tools import modassets
    generated = {}
    for directory, spec, raw in specs:
        assets = directory / 'assets.json'
        section = body.section(raw)
        if ('sources' in section and not section.get("asset_generators")) or not assets.is_file():
            continue
        if 'icons' in json.loads(assets.read_text()):
            continue
        out = Path(work) / 'gen-mod' / spec['name']
        try:
            result = modassets.generate(directory.resolve(), out, python=sys.executable,
                                        target=target, selection=sorted(selection))
        except modassets.TargetAssetError as error:
            raise LibraryTargetBlocked(spec['name'], str(error)) from error
        except modassets.AssetError as error:
            raise ValueError(f'mod {spec["name"]}: {error}') from error
        generated[spec['name']] = (out, result['sources'] if result else [])
    return generated


LDR_PC_NEXT_WORD = 0xe51ff004   # ldr pc, [pc, #-4]


def weak_references(path):
    """Undefined weak symbols of one object (a library's optional hook, such as lib/settings'
    x70_settings_request_save): the link leaves them zero when nothing defines them."""
    from elftools.elf.elffile import ELFFile
    table = ELFFile(io.BytesIO(Path(path).read_bytes())).get_section_by_name('.symtab')
    return {symbol.name for symbol in (table.iter_symbols() if table else ())
            if symbol.name and symbol['st_shndx'] == 'SHN_UNDEF'
            and symbol['st_info']['bind'] == 'STB_WEAK'}


def global_defined_symbols(path):
    """Non-local defined symbol names of one compiled object (STB_LOCAL cannot satisfy external imports)."""
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(io.BytesIO(Path(path).read_bytes()))
    table = elf.get_section_by_name('.symtab')
    return {symbol.name for symbol in (table.iter_symbols() if table else ())
            if symbol.name and symbol['st_shndx'] not in ('SHN_UNDEF', 'SHN_COMMON', 'SHN_ABS')
            and symbol['st_info']['type'] not in ('STT_SECTION', 'STT_FILE')
            and symbol['st_info']['bind'] != 'STB_LOCAL'}


def map_symbols(target, entry, symbols, unit_objects):
    """{name: address} of the target symbol map's rows (`mod_symbols.load_map`: located X70
    names and native exports, each verified against the firmware) for the names the units
    import that neither they nor the target's `symbols` define. The map is loaded only then,
    so a build whose stock names are all target symbols (every X-T20 port) needs no corpus.
    A row that names a target symbol at another address is refused."""
    defined, undefined = set(symbols), set()
    for _, paths in unit_objects:
        for path in paths:
            _, _, imports = object_symbols(path)
            defined.update(global_defined_symbols(path))
            undefined.update(imports - weak_references(path))   # optional: may stay zero
    # The linker script defines the section bounds (__xpp_*, __x70mod_*, __fm_feature_registry_*)
    # and the icon IDs.
    wanted = {name for name in undefined - defined
              if not name.startswith(('__xpp_', '__x70mod_', '__fm_feature_registry_'))
              and not name.endswith('__xpp_icon_id')}
    return symbol_map_addresses(target, entry, symbols, wanted)


def jump_stub_destination(entry, address):
    """Where the two-word stub `ldr pc, [pc, #-4]` at address jumps, or None when the firmware
    holds other code there. Stock reaches kernel routines through such stubs in its main unit, so
    a located row can name the stub of a routine the target declares at its body."""
    from tools import firmware_registry
    for base, data in firmware_registry.regions(entry):
        if base <= address and address + 8 <= base + len(data):
            instruction, destination = struct.unpack_from('<2I', data, address - base)
            return destination if instruction == LDR_PC_NEXT_WORD else None
    return None


def symbol_map_addresses(target, entry, symbols, wanted):
    """{name: address} of the wanted names the target's symbol map places. A row that names a
    target symbol at another address is refused, unless it is a jump stub to that symbol."""
    if not wanted or not target.get('symbol_map'):
        return {}
    from decomp.tools import mod_symbols
    try:
        rows, _ = mod_symbols.load_map(ROOT / target['symbol_map'], entry,
                                       units=target.get('stock_units'))
    except stock_code.SymbolError as error:
        raise ValueError(f'{target["name"]} symbol map: {error}') from error
    found = {}
    for name, row in rows.items():
        address = int(row['other_address'], 0)
        if (name in symbols and symbols[name] != address
                and symbols[name] != jump_stub_destination(entry, address)):
            raise ValueError(f'{name}: symbol map address {address:#x} differs from the target '
                             f'symbol {symbols[name]:#x}')
        if name in wanted:
            found[name] = address
    return found


def object_symbols(path):
    """(hook record bytes, {defined symbol: ELF type}, {undefined symbol}) of one compiled object."""
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(io.BytesIO(Path(path).read_bytes()))
    hooks = elf.get_section_by_name('.x70mod.hooks')
    table = elf.get_section_by_name('.symtab')
    defined, undefined = {}, set()
    for symbol in table.iter_symbols() if table else ():
        if symbol.name and symbol['st_shndx'] == 'SHN_UNDEF':
            undefined.add(symbol.name)
        if not symbol.name or symbol['st_shndx'] in ('SHN_UNDEF', 'SHN_COMMON', 'SHN_ABS'):
            continue
        kind = symbol['st_info']['type']
        if kind in ('STT_SECTION', 'STT_FILE'):
            continue
        defined[symbol.name] = kind
    return (hooks['sh_size'] if hooks else 0), defined, undefined


def hook_object_info(path):
    """Symbols and the active imports of one compiled object.

    Ordinary FM_HOOK_ENTRY_ARGS references remain active: its mutable args and
    nonzero return can suppress or change the stock call. FM_HOOK_ENTRY_ARGS_OBSERVER
    has a separate, fixed thunk whose by-value callback cannot do either; only
    its verified pass-through relocations are excluded."""
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(io.BytesIO(Path(path).read_bytes()))
    hooks = elf.get_section_by_name('.x70mod.hooks')
    table = elf.get_section_by_name('.symtab')
    defined, undefined, audit_defined, audit_sizes = {}, set(), {}, {}
    for symbol in table.iter_symbols() if table else ():
        if symbol.name and symbol['st_shndx'] == 'SHN_UNDEF':
            undefined.add(symbol.name)
        if not symbol.name or symbol['st_shndx'] in ('SHN_UNDEF', 'SHN_COMMON', 'SHN_ABS'):
            continue
        kind = symbol['st_info']['type']
        if kind in ('STT_SECTION', 'STT_FILE'):
            continue
        defined[symbol.name] = kind
        if kind == 'STT_OBJECT' and symbol['st_info']['bind'] != 'STB_WEAK':
            audit_defined[symbol.name] = kind
            index = symbol['st_shndx']
            if isinstance(index, int) and elf.get_section(index)['sh_flags'] & 2:
                audit_sizes[symbol.name] = symbol['st_size']

    hook_data = hooks.data() if hooks else b''
    # Without hook records there is nothing to exclude, so skip relocation
    # parsing for the many objects that only define or import plain code.
    if not hook_data:
        return dict(hook_bytes=0, defined=defined, audit_defined=audit_defined, audit_sizes=audit_sizes,
                    undefined=undefined,
                    active_imports=set(undefined))

    relocations = []
    for section in elf.iter_sections():
        if section['sh_type'] not in ('SHT_REL', 'SHT_RELA'):
            continue
        target = elf.get_section(section['sh_info'])
        symbol_table = elf.get_section(section['sh_link'])
        for relocation in section.iter_relocations():
            symbol = symbol_table.get_symbol(relocation['r_info_sym'])
            if not symbol.name:
                continue
            relocations.append(dict(target=target, offset=relocation['r_offset'],
                                    symbol=symbol.name))

    relocation_sites = {}
    for row in relocations:
        relocation_sites.setdefault((row['target'].name, row['offset']), []).append(row)

    def rel_at(section_name, offset):
        return relocation_sites.get((section_name, offset), [])

    entry_targets = {}
    generated_relocations = set()
    for start in range(0, len(hook_data), XPP_HOOK_RECORD_SIZE):
        end = start + XPP_HOOK_RECORD_SIZE
        if end > len(hook_data) or struct.unpack_from('<I', hook_data, start)[0] != XPP_HOOK_KIND_INSN:
            continue
        at_address = rel_at('.x70mod.hooks', start + XPP_HOOK_ADDRESS_OFFSET)
        at_entry = rel_at('.x70mod.hooks', start + XPP_HOOK_VALUE_OFFSET)
        if len(at_address) != 1 or len(at_entry) != 1:
            continue
        target_name, entry_name = at_address[0]['symbol'], at_entry[0]['symbol']
        expected = struct.unpack_from('<I', hook_data, start + XPP_HOOK_EXPECTED_OFFSET)[0]
        entry_targets[entry_name] = (target_name, expected,
                                     ('.x70mod.hooks', start + XPP_HOOK_ADDRESS_OFFSET))

    def branch_word(section, offset, link):
        data = section.data()
        if offset < 0 or offset + 4 > len(data):
            return False
        word, = struct.unpack_from('<I', data, offset)
        opcode = 0x0b000000 if link else 0x0a000000
        return word >> 28 == 0xe and word & 0x0f000000 == opcode

    symbols = ({symbol.name: symbol for symbol in table.iter_symbols()
                if symbol.name and symbol['st_shndx'] not in ('SHN_UNDEF', 'SHN_COMMON', 'SHN_ABS')}
               if table else {})
    for entry_name, (target_name, expected, target_site) in entry_targets.items():
        entry = symbols.get(entry_name)
        if (entry is None or entry['st_info']['type'] != 'STT_FUNC' or
                not entry_name.endswith('_entry') or not isinstance(entry['st_shndx'], int)):
            continue
        entry_section = elf.get_section(entry['st_shndx'])
        if entry_section.name != f'.text.{entry_name}':
            continue
        entry_start, entry_size = entry['st_value'], entry['st_size']
        observer_name = entry_name[:-len('_entry')]
        entry_rows = rel_at(entry_section.name, entry_start + XPP_OBSERVER_CONTINUATION_OFFSET)
        handler_rows = rel_at(entry_section.name, entry_start + XPP_OBSERVER_CALL_OFFSET)
        entry_data = entry_section.data()
        observer_shape = False
        if entry_size == XPP_OBSERVER_ENTRY_SIZE and entry_start + entry_size <= len(entry_data):
            words = struct.unpack_from('<15I', entry_data, entry_start)
            observer_shape = (
                words[0:2] == (0xe92d000f, 0xe92d4010) and
                words[2:6] == (0xe59d0008, 0xe59d100c, 0xe59d2010, 0xe59d3014) and
                words[6:9] == (0xe1a0400d, 0xe3c4e007, 0xe1a0d00e) and
                branch_word(entry_section, entry_start + XPP_OBSERVER_CALL_OFFSET, True) and
                words[10:13] == (0xe1a0d004, 0xe8bd4010, 0xe8bd000f) and
                words[13] == expected and words[14] == XPP_HOOK_BRANCH_TO_TARGET_PLUS4 and
                len(handler_rows) == 1 and handler_rows[0]['symbol'] == observer_name and
                len(entry_rows) == 1 and entry_rows[0]['symbol'] == target_name
            )
        if observer_shape:
            generated_relocations.add(target_site)
            generated_relocations.add((entry_section.name,
                                       entry_start + XPP_OBSERVER_CONTINUATION_OFFSET))

    active_imports = {
        row['symbol'] for row in relocations
        if row['symbol'] in undefined and (row['target'].name, row['offset']) not in generated_relocations
    }
    # Preserve undefined symbols without relocations conservatively too.
    referenced_undefined = {row['symbol'] for row in relocations if row['symbol'] in undefined}
    active_imports |= undefined - referenced_undefined
    return dict(hook_bytes=hooks['sh_size'] if hooks else 0, defined=defined, audit_defined=audit_defined,
                audit_sizes=audit_sizes,
                undefined=undefined, active_imports=active_imports)


def audit_symbols(elf_bytes, ranges, object_infos, symbols):
    """Linked extents and uniquely defined input objects removed by the linker."""
    from collections import Counter
    from elftools.elf.elffile import ELFFile
    counts = Counter(name for info in object_infos for name in info['audit_defined'])
    elf = ELFFile(io.BytesIO(elf_bytes))
    table = elf.get_section_by_name('.symtab')
    result = dict(symbols)
    if table is None:
        return result, {}
    linked_names = set()
    for symbol in table.iter_symbols():
        linked_names.add(symbol.name)
        index = symbol['st_shndx']
        if (not symbol.name or symbol['st_info']['type'] != 'STT_OBJECT'
                or symbol['st_info']['bind'] == 'STB_WEAK' or not isinstance(index, int)):
            continue
        section = elf.get_section(index)
        low, high = symbol['st_value'], symbol['st_value'] + symbol['st_size']
        if (not section['sh_flags'] & 2 or low == high
                or not any(start <= low < high <= end for start, end in ranges)):
            continue
        if symbol['st_info']['bind'] == 'STB_LOCAL' and counts[symbol.name] != 1:
            continue
        result[symbol.name] = dict(value=low, size=symbol['st_size'], type='STT_OBJECT',
                                  bind=symbol['st_info']['bind'], section=section.name)
    # Keep names that exist outside the authorized ranges and ambiguous names as errors.
    # Only an absent symbol from a unique allocated input can have been garbage collected.
    discarded = {name: size for info in object_infos for name, size in info.get('audit_sizes', {}).items()
                 if size and counts[name] == 1 and name not in linked_names}
    return result, discarded


def writer_imports(objects):
    """Stock writer symbols actively referenced by one mod and its linked objects."""
    return set().union(*(row['active_imports'] for row in objects)) if objects else set()


def function_symbols(elf_bytes, low, high):
    """Addresses of the FUNC symbols (any binding, so naked thunks too) in [low, high)."""
    from elftools.elf.elffile import ELFFile
    table = ELFFile(io.BytesIO(elf_bytes)).get_section_by_name('.symtab')
    return {symbol['st_value'] for symbol in (table.iter_symbols() if table else ())
            if symbol['st_info']['type'] == 'STT_FUNC' and low <= symbol['st_value'] < high}


STOCK_CALLBACK_PREFIX = 'xpp_stock_callback_'   # XPP_STOCK_CALLBACK's alias (xpp_stock_entry.h)


def thumb_functions(elf_bytes):
    """Named, tagged mod functions that can be passed to stock as callbacks.

    The linker may add unnamed function symbols for padding or thunks when
    the veneer table changes placement. They are not callback targets. Cold
    text and data text add only the functions XPP_STOCK_CALLBACK marks: the
    table has no room for all of theirs.
    """
    from elftools.elf.elffile import ELFFile

    elf = ELFFile(io.BytesIO(elf_bytes))
    table = elf.get_section_by_name('.symtab')

    def spans(*names):
        return [(section['sh_addr'], section['sh_addr'] + section['sh_size'])
                for name in names if (section := elf.get_section_by_name(name)) is not None]

    every, marked = spans('.text', TEXT_REGION_SECTION), spans('.x70mod.cold_text', DATA_TEXT_SECTION)
    if not every + marked or table is None:
        return ()

    def callback(symbol):
        value = symbol['st_value']
        return (any(low <= value < high for low, high in every)
                or symbol.name.startswith(STOCK_CALLBACK_PREFIX)
                and any(low <= value < high for low, high in marked))

    return tuple(sorted((symbol.name, symbol['st_value']) for symbol in table.iter_symbols()
                        if symbol['st_info']['type'] == 'STT_FUNC'
                        and symbol.name
                        and not symbol.name.endswith(('_veneer', '_from_arm', '_from_thumb'))
                        and symbol['st_value'] & 1
                        and callback(symbol)))


def linked_hook_records(elf, mod, owners=()):
    hooks = elf['sections'].get('.x70mod.hooks')
    if not hooks:
        return []
    strings = elf['sections'].get('.x70mod.strings', dict(address=0, data=b''))
    return mod.parse_records((hooks['address'], hooks['data']),
                             (strings['address'], strings['data']), owners)


def thumb_stock_entries(elf_bytes):
    """Thumb callback addresses in the order stock-entry lookup requires."""
    return sorted({value for _, value in thumb_functions(elf_bytes)})


def thumb_hook_entries(elf_bytes, mod, entries):
    """Thumb targets named by stock patch records."""
    return sorted(set(entries).intersection(
        row['value'] for row in linked_hook_records(mod.read_elf(elf_bytes), mod)))


def stock_veneers(elf, entries, hook_entries=()):
    """Verify the ARM representations of tagged Thumb entries."""
    symbols, sections = elf['symbols'], elf['sections']
    if '__xpp_stock_veneers_start' not in symbols:
        return {}

    def table(name, section, targets):
        start = symbols[f'__xpp_{name}_start']['value']
        end = symbols[f'__xpp_{name}_end']['value']
        low = section['address']
        if (start & 3 or end - start != 8 * len(targets)
                or not low <= start <= end <= low + section['size']):
            raise ValueError(f'Invalid XPP {name} extent')
        for index, entry in enumerate(targets):
            offset = start - low + 8 * index
            if struct.unpack_from('<II', section['data'], offset) != (0xe51ff004, entry):
                raise ValueError(f'Invalid XPP stock veneer for {entry:#x}')
        return {entry: start + 8 * index for index, entry in enumerate(targets)}

    if '__xpp_hook_veneers_start' in symbols:
        table('stock_veneers', sections['.xpp.stock_veneers'], entries)
        return table('hook_veneers', sections['.text'], hook_entries)
    return table('stock_veneers', sections['.text'], entries)


def layout_refusals(body, specs, firmware_id):
    """{mod name: [messages]} for the mods whose declared layout fields this target has no
    reviewed evidence for: `mod_layout.requirements` per mod, as the X70 availability path
    reports them. The build refuses the same fields (`LayoutBlocked`), so mod.py leaves these
    mods out before compiling."""
    from decomp.tools import mod_layout
    _, fields = mod_layout.load(body.card().load_target(firmware_id))
    refusals = {}
    for spec in specs:
        _, errors = mod_layout.requirements([dict(name=spec['name'], meta=spec)], fields)
        if errors:
            refusals[spec['name']] = errors
    return refusals


def prepare_declarations(specs, target, work, strict=True):
    """The declaration environment of the Ninja ARM32 mod compile.

    Writes `work/target-include/x70mod_target.h` from `mod_layout.prepare` (reviewed
    layout constants of this target, force-included into every unit) and the generated
    `api.h` of the decompiled app into `work/generated`, with `include`, `app` and
    `modinc` symlinked beside them. Returns the report `mod_layout.prepare` produced.
    A mod that declares layout fields the target has no reviewed evidence for raises
    `LayoutBlocked` (with the field names) when `strict`, as mod.py's availability path
    treats those mods as unavailable rather than as a crash."""
    from decomp.tools import headers
    from decomp.tools import mod_layout
    from decomp.tools.build_io import symlink
    mods = [dict(name=spec['name'], meta=spec) for spec in specs]
    try:
        report = mod_layout.prepare(target, mods, work, strict=strict)
    except mod_layout.LayoutError as error:
        _, fields = mod_layout.load(target)
        required, errors = mod_layout.requirements(mods, fields)
        raise LayoutBlocked(errors or [str(error)], required) from error
    symlink(DECOMP / 'include', work / 'include')
    symlink(DECOMP / 'app', work / 'app')
    symlink(HEADER.parent, work / 'modinc')
    headers.generate('app', work / 'generated', quiet=True)
    return report


# The names a unit's preprocessed source uses through FM_STOCK_WORD / FM_STOCK_WORD_NEXT (x70mod.h),
# which FM_HOOK_ENTRY_ARGS, FM_ARM32_LONG_ENTRY_ARGS, FM_HOOK_LONG_BRANCH and mod macros built on them expand to.
# The preprocessor has dropped the code that conditional compilation leaves out, and the
# parameters of a macro definition, so only live uses name a symbol.
STOCK_WORD_NEXT_USE = re.compile(r'\bFM_STOCK_WORD_NEXT_(\w+)')
STOCK_WORD_USE = re.compile(r'\bFM_STOCK_WORD_(?!NEXT_)(\w+)')


def stock_word_names(preprocessed):
    """The stock symbols a preprocessed source asks the stock word (and the word after it) of."""
    return set(STOCK_WORD_USE.findall(preprocessed)) | set(STOCK_WORD_NEXT_USE.findall(preprocessed))


def stock_word_header(path, names, symbols, image, resolve_names):
    """Write the header that defines FM_STOCK_WORD_<symbol> and FM_STOCK_WORD_NEXT_<symbol>
    for each of `names`.

    The values are the word at the symbol's address in the target's own stock image and the word
    after it, so the expected words of a hook come from the target and the source never carries
    one.
    `symbols` is the target's symbol table; `resolve_names(names)` returns {name: address}
    for the names it does not hold, from the target's symbol map. A symbol the target cannot
    place fails the build."""
    names = set(names)
    addresses = {name: symbols[name] for name in names if name in symbols}
    addresses.update(resolve_names(names - set(addresses)))
    missing = sorted(names - set(addresses))
    if missing:
        raise ValueError('stock word of a symbol the target does not place: ' + ', '.join(missing))
    lines = []
    for name in sorted(names):
        address = addresses[name]
        if not 0 <= address <= len(image) - 8 or address & 3:
            raise ValueError(f'stock word of {name}: {address:#x} is not an aligned word pair of the stock image')
        lines.append(f'#define FM_STOCK_WORD_{name} {struct.unpack_from("<I", image, address)[0]:#010x}')
        lines.append(f'#define FM_STOCK_WORD_NEXT_{name} {struct.unpack_from("<I", image, address + 4)[0]:#010x}')
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(''.join(line + '\n' for line in lines))


def declaration_flags(work):
    """Compiler arguments of that environment, in mod.py's order, for the end of a unit's
    include list so no X-T20 header is shadowed."""
    return [arg for name in ('include', 'app', 'modinc', 'generated', 'target-include')
            for arg in ('-I', str(Path(work) / name))] + [
        '-include', str(Path(work) / 'target-include/x70mod_target.h')]


def number(value):
    return int(value, 0) if isinstance(value, str) else value


def release_arm_size_policy(target):
    """Whether the target qualifies the Thumb ARM size policy for release images."""
    enabled = target.get("release_arm_size_policy", False)
    if type(enabled) is not bool:
        raise ValueError("release_arm_size_policy must be a boolean")
    return enabled


def target_header(target):
    """The header a target force-includes into every unit after the layout header, or None.

    A target names it with "header" (repository-relative, beside the target JSON in
    decomp/mods/targets/, a `.h` file). It sets the shared libraries' guarded switches and stock
    addresses where the body differs from the defaults those sources carry (x100f-212)."""
    name = target.get('header')
    if name is None:
        return None
    targets = (DECOMP / 'mods/targets').resolve()
    path = (ROOT / name).resolve() if isinstance(name, str) else None
    if path is None or path.parent != targets or path.suffix != '.h' or not path.is_file():
        raise ValueError(f'{target["name"]}: "header" must name a .h file in decomp/mods/targets: {name!r}')
    return path


def target_defines_header(target):
    """The header text a generated target's "defines" field becomes, or None without one.

    A generated XP4 target carries the macros its libraries read as located facts
    ({MACRO: hex value or list of hex values}) instead of naming a hand-written "header";
    the build renders them and force-includes the result. A target has one or the other.
    A located name that is text, such as internal-data-backup's file prefix, is
    {MACRO: {"text": "..."}} and renders as a C string of letters, digits and underscores.
    A located table that a library expands as an X-macro, such as custom-settings-bkt's
    (property, request offset) pairs, is {MACRO: {"x": [[number, ...], ...]}}: every entry has
    the same arity and renders as `#define MACRO(X) X(a, b) X(c, d)`."""
    defines = target.get('defines')
    if defines is None:
        return None
    if not isinstance(defines, dict) or not defines:
        raise ValueError(f'{target["name"]}: "defines" must map macro names to values')
    lines = ['/* Generated from the target\'s located defines; do not edit. */',
             '#ifndef X70MOD_TARGET_DEFINES_H', '#define X70MOD_TARGET_DEFINES_H']
    for name, value in sorted(defines.items()):
        if not isinstance(name, str) or not re.fullmatch(r'[A-Z][A-Z0-9_]*', name):
            raise ValueError(f'{target["name"]}: invalid define name {name!r}')
        if isinstance(value, dict) and set(value) == {'x'}:
            entries = value['x']
            if (not isinstance(entries, list) or not entries
                    or any(not isinstance(entry, list) or not entry for entry in entries)
                    or len({len(entry) for entry in entries}) != 1):
                raise ValueError(f'{target["name"]}: define {name} X-macro entries must be nonempty lists of one arity')
            rows = []
            for entry in entries:
                numbers = [number(item) if isinstance(item, str) else None for item in entry]
                if any(type(item) is not int or not 0 <= item <= 0xFFFFFFFF for item in numbers):
                    raise ValueError(f'{target["name"]}: define {name} X-macro entries must be 32-bit numbers')
                rows.append('X(' + ', '.join(f'{item:#x}u' for item in numbers) + ')')
            lines.append(f'#define {name}(X) ' + ' '.join(rows))
            continue
        if isinstance(value, dict):
            text = value.get('text') if set(value) == {'text'} else None
            if not isinstance(text, str) or not re.fullmatch(r'[A-Za-z0-9_]{1,16}', text):
                raise ValueError(f'{target["name"]}: define {name} text must be 1 to 16 letters, digits or underscores')
            lines.append(f'#define {name} "{text}"')
            continue
        values = value if isinstance(value, list) else [value]
        numbers = [number(item) if isinstance(item, str) else None for item in values]
        if not numbers or any(type(item) is not int or not 0 <= item <= 0xFFFFFFFF for item in numbers):
            raise ValueError(f'{target["name"]}: define {name} must be 32-bit numbers')
        lines.append(f'#define {name} ' + ', '.join(f'{item:#x}u' for item in numbers))
    return '\n'.join([*lines, '#endif', ''])


def branch_reach_flags(target):
    """Compiler flags for the target's branch reach between its mod region and the stock code.

    "short" (the default): mod code reaches every stock symbol it calls or hooks with a direct
    branch (+-32 MiB). "long": the region lies out of that reach, so calls are compiled as
    -mlong-calls (address in a register, no linker stub) and XPP_LONG_BRANCHES selects the
    two-word long entry hooks."""
    reach = target.get('branch_reach', 'short')
    if reach == 'short':
        return ()
    if reach == 'long':
        return ('-mlong-calls', '-DXPP_LONG_BRANCHES=1')
    raise ValueError(f'{target["name"]}: unknown branch_reach {reach!r}')


def card_region(target, region):
    """Select an executable SD card region by its checked name or exact range."""
    if region is None:
        # The target's image region, else its first executable one.
        region = target.get('image_region')
    if region is None:
        chosen = next((r for r in target['card_regions'] if r.get('executable')), None)
    elif isinstance(region, str):
        chosen = next((r for r in target['card_regions'] if r['name'] == region), None)
    else:
        low, size = region
        chosen = next((r for r in target['card_regions']
                       if (number(r['address']), number(r['size'])) == (low, size)), None)
    if chosen is None or not chosen.get('executable'):
        raise ValueError(f'{target["firmware"]} has no executable qualified region {region!r}')
    return chosen


def foreign_card_regions(target, chosen):
    """Names of the regions that only another executable region names (the standalone NOR backup's buffer).

    They belong to that region's own card, which never holds the mods of `chosen`, so a region of `chosen` may cover them."""
    kinds = ('data_region', 'text_region', 'bulk_region')
    return ({r[kind] for r in target['card_regions'] if r['name'] != chosen['name'] for kind in kinds if kind in r}
            - {chosen[kind] for kind in kinds if kind in chosen})


def card_bulk_region(target, chosen):
    """The bulk zero SD card region an executable region names (`"bulk_region"`), or None.

    The region is writable, not executable, and not on the card: the mod's `bulk-zero`
    library clears its linked extent at start, so a build lists only what it uses."""
    name = chosen.get('bulk_region')
    if name is None:
        return None
    bulk = next((r for r in target['card_regions'] if r['name'] == name), None)
    if bulk is None or bulk.get('executable') or not bulk.get('writable'):
        raise ValueError(f'{target["firmware"]} region {chosen["name"]} names no writable non-executable bulk region {name!r}')
    foreign = foreign_card_regions(target, chosen)
    spans = [(number(r['address']), number(r['address']) + number(r['size']))
             for r in target['card_regions'] if r['name'] != name and r['name'] not in foreign]
    low, high = number(bulk['address']), number(bulk['address']) + number(bulk['size'])
    if low & 3 or any(low < other_high and other_low < high for other_low, other_high in spans):
        raise ValueError(f'{target["firmware"]} bulk region {name} is unaligned or overlaps another region')
    if type(bulk.get('retained', False)) is not bool:
        raise ValueError(f'{target["firmware"]} bulk region {name}: retained must be a boolean')
    return bulk


def card_data_region(target, chosen, *, with_extension=False):
    """The data region an executable region names (`"data_region"`), or None.

    The region may be marked executable: then it also holds the cold text
    after its read-only part, and `data_region_bytes` checks that placement.
    A non-executable data region still refuses code there."""
    name = chosen.get('data_region')
    if name is None:
        return None
    data = next((r for r in target['card_regions'] if r['name'] == name), None)
    if data is None:
        raise ValueError(f'{target["firmware"]} region {chosen["name"]} names no data region {name!r}')
    low, high = number(data['address']), number(data['address']) + number(data['size'])
    code_low, code_high = number(chosen['address']), number(chosen['address']) + number(chosen['size'])
    if low & 3 or (low < code_high and code_low < high):
        raise ValueError(f'{target["firmware"]} data region {name} is unaligned or overlaps {chosen["name"]}')
    if with_extension and (extent := card_extension_region(target, chosen)):
        extension_start = number(extent['address'])
        if extension_start == low:
            start = extension_start + number(extent['size'])
            return dict(data, address=hex(start), size=hex(high - start))
    return data


def card_text_region(target, chosen):
    """The second executable region an executable region names (`"text_region"`), or None.

    The SD card carries it as its own file, loaded with the primary region before stock starts,
    so any mod code may run there. Its `"text_owners"` name the mods and libraries (an owner name,
    or a prefix such as `lib-focal` for every `lib-focal/...` library) whose `.text` links there;
    their read-only and writable data stays where the primary region places it. An empty list keeps
    the region reserved and links nothing there."""
    name = chosen.get('text_region')
    if name is None:
        return None
    if chosen.get('extension_region') is not None:
        raise ValueError(f'{chosen["name"]}: a text region and an extension region exclude each other')
    region = card_region(target, name)
    owners = region.get('text_owners')
    if (region is chosen or not isinstance(owners, list) or len(owners) != len(set(owners))
            or any(not isinstance(owner, str) or not owner or owner.endswith('/') for owner in owners)):
        raise ValueError(f'text region {name} needs a list of distinct owner names in text_owners')
    low, size = number(region['address']), number(region['size'])
    foreign = foreign_card_regions(target, chosen)
    if low % 64 or not size or size % 64 or any(
        low < number(row['address']) + number(row['size']) and number(row['address']) < low + size
        for row in target['card_regions'] if row is not region and row['name'] not in foreign
    ):
        raise ValueError(f'text region {name} is unaligned or overlaps another region')
    return region


def text_region_objects(region, objects):
    """The object paths whose owner the text region names, in link order.

    `objects` holds (owner, path) pairs. An owner matches a name exactly or as a path prefix."""
    names = region['text_owners']
    return tuple(path for owner, path in objects
                 if any(owner == name or owner.startswith(name + '/') for name in names))


def card_extension_region(target, chosen):
    """The optional second executable extent named by the primary region."""
    name = chosen.get('extension_region')
    if name is None:
        return None
    extent = card_region(target, name)
    low, size = number(extent['address']), number(extent['size'])
    data = card_data_region(target, chosen)
    # A release may use a qualified prefix of its normal data region for the
    # executable extent. Builds without the extension retain the full region.
    prefix = (data and number(data['address']) == low and size < number(data['size']))
    if extent is chosen or low % 64 or not size or any(
        low < number(row['address']) + number(row['size']) and number(row['address']) < low + size
        for row in target['card_regions'] if row is not extent
        and not (prefix and row['name'] == data['name'])
    ):
        raise ValueError(f'extension region {name} is unaligned or overlaps another region')
    return extent




def selected_icon_id_aliases(target, icons):
    """Emit aliases only when the optional icon provider is linked."""
    aliases = target.get('icon_id_aliases', {})
    if not isinstance(aliases, dict) or any(
        not isinstance(symbol, str) or re.fullmatch(r'[A-Za-z_][A-Za-z_0-9]*', symbol) is None
        for pair in aliases.items() for symbol in pair
    ):
        raise ValueError('icon_id_aliases requires linker identifier pairs')
    names = set(icons)
    if names.intersection(aliases):
        raise ValueError('icon_id_aliases cannot replace an enrolled icon')
    return tuple((alias, name) for alias, name in sorted(aliases.items()) if name in names)


def paired_region_option(chosen, data_region, option):
    """Validate a linker option that requires a paired data region."""
    enabled = chosen.get(option, False)
    if type(enabled) is not bool:
        raise ValueError(f'{chosen["name"]}: {option} must be a boolean')
    if enabled and data_region is None:
        raise ValueError(f'{chosen["name"]}: {option} requires a paired data region')
    return enabled


def verify_image(body, elf_bytes, *, image, target, chosen, cpu, flags, symbols, record_owners,
                 boot_inits, specs, libraries, library_specs, imported_by, defined_by, selection, object_infos,
                 packages, mod):
    """Verify a linked SD card payload against stock and compute its manifest.

    library_specs: the linked libraries' lib.json objects, as the link plan recorded them.
    packages: the linked mods and libraries with their whole manifests.
    Returns the verified file payloads by name and the manifest."""
    from decomp.tools import mod_entry, mod_phase, mod_stock_values
    from tools import firmware_registry
    from tools.sd_boot.image import sha
    from tools.sd_boot.xpp_mods import library_audit, resolve_audit, target_audit

    address = number(chosen['address'])
    elf = mod.read_elf(elf_bytes)
    records = linked_hook_records(elf, mod, record_owners)
    overridden = sorted(record['name'] for record in records if record['kind'] == 4)
    if overridden:
        raise mod.ModError('SD card images apply no stock overrides: ' + ', '.join(overridden))
    if '.x70mod.cold_text' in elf['sections']:
        from decomp.tools import mod_cold_text

        mod_cold_text.verify(elf_bytes, records, chosen.get('cold_text_page_references', []),
                             chosen.get('cold_text_live_view_references', []))
    firmware = firmware_registry.load(target['firmware'])
    ranges = mod_phase.phase_ranges(firmware, infer_kernel_bss=False, device_selector=target.get('device_selector'))
    mod_phase.hook_phases(elf_bytes, records, ranges)
    entries = thumb_stock_entries(elf_bytes)
    veneers = stock_veneers(elf, entries, thumb_hook_entries(elf_bytes, mod, entries))
    for record in records:
        record['value'] = veneers.get(record['value'], record['value'])

    def read_word(at):
        if not 0 <= at <= len(image) - 4 or at & 3:
            raise ValueError(f'{at:#x}: hook word lies outside the aligned stock image')
        return struct.unpack_from('<I', image, at)[0]

    lowered, entry_patches = mod_entry.arm32_records(records, elf, read_word, mod.encode_branch)
    if entry_patches:
        elf_bytes = mod.patch_elf_many(elf_bytes, entry_patches)
        elf = mod.read_elf(elf_bytes)
    sections, end = elf['sections'], elf['symbols']['__x70mod_region_end']['value']
    region_bytes = bytearray(end - address)
    for name in ('.text', '.rodata', '.data', '.x70mod.shared', '.bss'):
        if name in sections and address <= sections[name]['address'] < end:
            section = sections[name]
            if (name in ('.rodata', '.bss') and (section['address'] < address
                    or section['address'] + section['size'] > end)):
                # A data-region target links .rodata and, when the executable
                # region is full, .bss outside it.
                continue
            region_bytes[section['address'] - address:section['address'] - address + section['size']] = \
                section['data'] if not section['nobits'] else bytes(section['size'])
    extension_reserved = '__xpp_extension_storage_end' in elf['symbols']
    data_bytes, data_range = data_region_bytes(target, chosen, sections, elf['symbols'], elf_bytes,
                                               with_extension=extension_reserved)
    extension_entry, extension_bytes = extension_region_bytes(
        target, chosen, sections, elf['symbols'], has_updater='extension' in libraries)
    text_entry, text_bytes = text_region_bytes(target, chosen, sections, elf['symbols'])
    text_range = None if text_entry is None else (number(text_entry['address']),
                                                  number(text_entry['address']) + len(text_bytes))
    # Stock may branch to and call mod code in either linked executable range.
    linked_text = [(address, end), *([text_range] if text_range else [])]
    data_text_section = sections.get(DATA_TEXT_SECTION)
    if data_text_section and data_text_section['size']:
        check_data_text_entries(records, boot_inits,
                                (data_text_section['address'],
                                 data_text_section['address'] + data_text_section['size']))
    event_names = [name.removeprefix('fm_ev_') for name in mod.event_sections(library_specs)
                   if name.startswith('fm_ev_')]
    subscribers = list(mod_phase.subscribers(elf_bytes, event_names, 4))
    for record in lowered:
        if record['kind'] not in REGION_KINDS:
            raise ValueError(f'{mod.KINDS[record["kind"]]} record {record["name"]} is not supported on {body.label}')
        if record['kind'] != 3 and not any(low <= record['value'] < high for low, high in linked_text):
            raise ValueError(f'{record["name"]} branches outside the mod region')
    named = {value: name for name, value in symbols.items()}
    words = mod.plan_words(lowered, [], read_word,
                           lambda at: named.get(at, f'{at:#x}'))
    mod.check_displaced_words(words, read_word)
    stock_values = mod_stock_values.check(
        words, elf_bytes, elf, firmware=target['firmware'], symbols=symbols, read_stock=read_word,
        components=packages)
    by_address = {record['address']: record for record in lowered}
    for word in words:
        record = by_address[word['address']]
        word['site_kind'] = record['site_kind']
        if 'phase' in record:
            word['phase'] = record['phase']
    # Target SD card words (the boot-time mapping of the mod region) apply to every build; they are stock data edits.
    card_words = target.get('card_words', [])
    if extension_entry:
        extension_words = {number(row['address']): row for row in target.get('extension_card_words', [])}
        card_words = [extension_words.pop(number(row['address']), row) for row in card_words]
        card_words.extend(extension_words.values())
    for edit in card_words:
        at, old, new = (number(edit[k]) for k in ('address', 'old', 'new'))
        if struct.unpack_from('<I', image, at)[0] != old or any(w['address'] == at for w in words):
            raise ValueError(f'Target SD card word {edit["name"]} does not match the SD card or conflicts with a hook')
        words.append(dict(address=at, old=old, new=new, kind='card-word', name=edit['name'], symbol=edit['name']))
    words.sort(key=lambda w: w['address'])
    text = sections.get('.text', dict(address=address, size=0))
    check_entry_points(words, function_symbols(elf_bytes, address, end) | set(veneers.values()), (address, end),
                       (text['address'], text['address'] + text['size']), mod.decode_branch)
    if text_range is not None:
        check_entry_points(words, function_symbols(elf_bytes, *text_range), text_range, text_range,
                           mod.decode_branch)
    if data_range is not None:
        check_no_branch_into(words, data_range, mod.decode_branch)
    read_ranges = [(address, end)]
    if text_range is not None:
        read_ranges.append(text_range)
    if extension_entry:
        low = number(extension_entry['address'])
        read_ranges.append((low, low + len(extension_bytes)))
    if data_range is not None:
        read_ranges.append(data_range)
    read_symbols, discarded_reads = audit_symbols(elf_bytes, read_ranges, object_infos, elf['symbols'])
    audited = []
    for spec in specs:
        # A mod's exception may name the hooks of the libraries it links (their records are owned
        # by 'lib-<name>'). Library declarations are read-only and resolved below.
        linked = library_closure(libraries, spec.get('libs', []))
        owners = {spec['name'], *('lib-' + library for library in linked)}
        hooks_by_symbol = {w['symbol']: w['address'] for w in words
                           if w.get('mod') in owners and w['kind'] != 'card-word'}
        # Only the mod's own objects answer for the mod's write declarations; a writer a linked
        # library alone references is that library's declaration (`library_audit`).
        imports = set(imported_by.get(spec['name'], set()))
        # Explicit mod reads can name linked data. A library's own exact reads
        # are inherited separately, using only that library's definitions.
        defined = {}
        for library in linked:
            defined.update(defined_by.get('lib-' + library, {}))
        defined.update(defined_by.get(spec['name'], {}))
        resolved = resolve_audit(spec, target, hooks_by_symbol, defined, read_symbols, imports)
        audited.append(inherit_library_stock_reads(resolved, libraries, linked, target,
                                                   defined_by, read_symbols, discarded=discarded_reads))
    bulk_entries = bulk_manifest(target, chosen, elf['symbols'], sections)
    bulk_range = (number(bulk_entries[0]['address']), number(bulk_entries[0]['address']) + bulk_entries[0]['size']) if bulk_entries else None
    # Each linked library's own write declarations, once per library however many mods link it.
    library_audits = [library_audit(name, target, libraries[name].get('audit', {}),
                                   imported_by.get('lib-' + name, set()))
                      for name in sorted(libraries)]
    library_audits = [row for row in library_audits
                      if row['persistent_writes'] or row['writer_calls']]
    # These images have one compiler mode, so the walkthrough runner's release
    # check needs it named; arm32 builds choose release or debug per build.
    payloads = {'region.bin': bytes(region_bytes), DATA_REGION_FILE: data_bytes, 'mods.elf': elf_bytes}
    if extension_entry:
        payloads[EXTENSION_REGION_FILE] = extension_bytes
    if text_entry:
        payloads[TEXT_REGION_FILE] = text_bytes
    manifest = dict(target=target['firmware'], firmware_sha256=target['firmware_sha256'], mode='image',
                    build_mode='release',
                    cpu=cpu.identifier, toolchain=cpu.toolchain, flags=flags, mods=selection,
                    overrides=[], sections={},
                    inits=[dict(mod=i['mod'], name=i['name'], stage=i['stage'], event=i['event'],
                                address=hex(i['address']), subscriber=hex(i['subscriber']), phase=i['phase']) for i in boot_inits],
                    subscribers=[dict(event=i['event'], name=i['name'], address=hex(i['address']),
                                      subscriber=hex(i['subscriber']), phase=i['phase']) for i in subscribers],
                    stock_values=stock_values,
                    audit=dict(target=target_audit(target), mods=audited, libs=library_audits),
                    regions=[dict(name=chosen['name'], file='region.bin', address=hex(address),
                                  size=len(region_bytes), sha256=sha(bytes(region_bytes))),
                             *([dict(name=card_data_region(target, chosen)['name'], file=DATA_REGION_FILE,
                                     address=hex(data_range[0]), size=len(data_bytes), sha256=sha(data_bytes))]
                               if data_bytes else []),
                             *([text_entry] if text_entry else []),
                             *([extension_entry] if extension_entry else []),
                             *bulk_entries],
                    words=[dict(address=hex(w['address']), old=hex(w['old']), new=hex(w['new']), kind=w['kind'],
                                name=w['name'], symbol=w['symbol'],
                                **({key: w[key] for key in ('phase', 'site_kind') if key in w})) for w in words],
                    symbols={name: hex(value['value']) for name, value in sorted(elf['symbols'].items())
                             if address <= value['value'] < end
                             or any(low <= value['value'] <= high for low, high in read_ranges[1:])
                             or (bulk_entries and bulk_range[0] <= value['value'] <= bulk_range[1])})
    return payloads, manifest


DATA_REGION_FILE = 'region-data.bin'
EXTENSION_REGION_FILE = 'region-extension.bin'
TEXT_REGION_FILE = 'region-text.bin'


def text_region_bytes(target, chosen, sections, symbols):
    """The linked text region's manifest entry and bytes, or (None, b'') when nothing links there.

    Refuses a text section outside its declared region and any other section inside it."""
    from tools.sd_boot.image import sha

    region = card_text_region(target, chosen)
    section = sections.get(TEXT_REGION_SECTION)
    if region is None:
        if section is not None and section['size']:
            raise ValueError(f'{TEXT_REGION_SECTION} is linked without a declared text region')
        return None, b''
    low, capacity = number(region['address']), number(region['size'])
    for name, other in sections.items():
        if (name != TEXT_REGION_SECTION and other['size']
                and other['address'] < low + capacity and low < other['address'] + other['size']):
            raise ValueError(f'Section {name} links inside the text region {region["name"]}')
    if section is None or not section['size']:
        return None, b''
    start = symbols['__x70mod_text_region_start']['value']
    end = symbols['__x70mod_text_region_end']['value']
    if (section['address'] != low or start != low or end != low + section['size'] or end > low + capacity
            or not section['executable'] or section['writable'] or section['nobits']):
        raise ValueError(f'{TEXT_REGION_SECTION} must be code at the start of the text region {region["name"]}')
    data = bytes(section['data'])
    return dict(name=region['name'], file=TEXT_REGION_FILE, address=hex(low), size=len(data), sha256=sha(data)), data


def extension_region_bytes(target, chosen, sections, symbols, *, has_updater):
    from tools.sd_boot.image import sha

    extent = card_extension_region(target, chosen)
    end = symbols.get('__xpp_extension_storage_end', {}).get('value')
    if end is None:
        return None, b''
    if extent is None:
        raise ValueError('linked extension storage needs a declared extent')
    low = number(extent['address'])
    limit = low + number(extent['size'])
    tail = limit - number(chosen['extension_bytes'] if has_updater else 0)
    if (not low <= end <= tail
            or symbols['__xpp_extension_start']['value'] != tail
            or symbols['__xpp_extension_end']['value'] != limit):
        raise ValueError('linked extension storage or executable tail exceeds its extent')
    cold_end = symbols.get('__xpp_cold_text_end', {}).get('value', end)
    cold_section = sections.get('.x70mod.cold_text')
    if not (cold_section and cold_section['size']):
        # The link kept no cold text. Its end symbol may then mark a place in the data region.
        cold_end = end
    cold_in_extent = bool(cold_section and cold_section['size']
                          and low <= cold_section['address'] < limit)
    if not cold_section or not cold_section['size']:
        cold_end = end
    elif not cold_in_extent:
        # Cold text linked into an executable data region: this extent's
        # payload ends at the resident storage; data_region_bytes checks
        # the cold text in its own region.
        if (cold_end != cold_section['address'] + cold_section['size']
                or not (cold_section['address'] + cold_section['size'] <= low
                        or cold_section['address'] >= limit)):
            raise ValueError('linked cold text is neither in its executable extent nor outside it')
        cold_end = end
    elif not end <= cold_end <= tail:
        raise ValueError('linked cold text exceeds its executable extent')
    data = bytearray(cold_end - low)
    for name, section in sections.items():
        address, size = section['address'], section['size']
        if not size or not (address < limit and low < address + size):
            continue
        veneers = name == '.xpp.stock_veneers' and not section['writable']
        writable = (name in ('.data', '.x70mod.shared', '.bss') and section['writable']
                    and not section['executable'])
        cold = name == '.x70mod.cold_text' and section['executable'] and not section['writable'] and not section['nobits']
        if cold and not cold_in_extent:
            continue    # linked into the data region; checked there
        if cold:
            if not end <= address < address + size == cold_end:
                raise ValueError('cold text must follow resident storage')
        elif not (veneers or writable) or not low <= address <= address + size <= end:
            raise ValueError(f'{name} is outside the checked resident extent')
        if not section['nobits']:
            data[address - low:address - low + size] = section['data']
    if not data:
        return None, b''
    payload = bytes(data)
    return dict(name=extent['name'], file=EXTENSION_REGION_FILE, address=hex(low),
                size=len(data), sha256=sha(payload)), payload


def bulk_manifest(target, chosen, symbols, sections):
    """The manifest entry of the linked bulk zero storage (none when nothing links there).

    The entry has no file: the SD card carries none of it and `bulk-zero` clears it at start."""
    bulk = card_bulk_region(target, chosen)
    if bulk is None:
        return []
    low, capacity = number(bulk['address']), number(bulk['size'])
    start = symbols.get('__x70mod_bulk_region_start', {}).get('value')
    end = symbols.get('__x70mod_bulk_region_end', {}).get('value')
    if start != low or end is None or not low <= end <= low + capacity:
        raise ValueError(f'The link did not place {BULK_REGION_SECTION} at the bulk region {bulk["name"]} ({low:#x})')
    for name, section in sections.items():
        if section['address'] < low + capacity and low < section['address'] + section['size'] and name != BULK_REGION_SECTION:
            raise ValueError(f'Section {name} links inside the bulk region {bulk["name"]}')
    if end == low:
        return []
    section = sections[BULK_REGION_SECTION]
    if section['executable'] or not section['writable'] or not section['nobits']:
        raise ValueError(f'{BULK_REGION_SECTION} must hold zero-initialized writable data only')
    if 'bulk_zero_ready' not in symbols:
        raise ValueError(f'{BULK_REGION_SECTION} needs the bulk-zero library, which clears it at start')
    return [dict(name=bulk['name'], address=hex(low), size=end - low, initialization='uninitialized',
                 section=BULK_REGION_SECTION)]


def data_region_bytes(target, chosen, sections, symbols, elf_bytes, *, with_extension=False):
    """The linked data region's bytes and its (start, end), or (b'', None) without one.

    The region is `.x70mod.data_region` (initialized read-only data), then, when the
    region is marked executable, `.x70mod.cold_text` (cold code, checked by caller) and
    `.x70mod.data_text` (ordinary code direct calls may enter),
    then on a writable data region (`"writable"` on its `card_regions` entry)
    `.data`, `.x70mod.shared` and `.bss`, then `.x70mod.data_region_zero`
    (zero-filled writable buffers). Zero-initialized sections are
    written to the file as zeros, so every boot starts them zeroed. Refuses code
    in a non-executable region, writable data in a region that is not writable,
    and any other section linked inside its range."""
    data = card_data_region(target, chosen, with_extension=with_extension)
    if data is None:
        return b'', None
    low, capacity = number(data['address']), number(data['size'])
    start = symbols.get('__x70mod_data_region_start', {}).get('value')
    end = symbols.get('__x70mod_data_region_end', {}).get('value')
    if start != low or end is None or not low <= end <= low + capacity:
        raise ValueError(f'The link did not place {DATA_REGION_SECTION} at the data region {data["name"]} ({low:#x})')
    writable = (('.data', '.x70mod.shared', '.bss') if data.get('writable') else ()) + (DATA_REGION_ZERO_SECTION,)
    zero = ('.bss', DATA_REGION_ZERO_SECTION)
    cold_section = sections.get('.x70mod.cold_text')
    cold_range = None
    if cold_section and cold_section['size']:
        if not data.get('executable'):
            raise ValueError(f'Cold text links inside the non-executable data region {data["name"]}')
        cold_range = (cold_section['address'], cold_section['address'] + cold_section['size'])
        ro_end = symbols.get('__x70mod_data_region_ro_end', {}).get('value')
        cold_end = symbols.get('__xpp_cold_text_end', {}).get('value')
        zero_section = sections.get(DATA_REGION_ZERO_SECTION)
        if (ro_end is None or cold_range[0] < ro_end or cold_end != cold_range[1]
                or (zero_section and zero_section['size'] and cold_range[1] > zero_section['address'])):
            raise ValueError('Cold text must link after the data region read-only part and before its zero storage')
    data_text_section = sections.get(DATA_TEXT_SECTION)
    data_text_range = None
    if data_text_section and data_text_section['size']:
        if not data.get('executable'):
            raise ValueError(f'Data text links inside the non-executable data region {data["name"]}')
        data_text_range = (data_text_section['address'],
                           data_text_section['address'] + data_text_section['size'])
        ro_end = symbols.get('__x70mod_data_region_ro_end', {}).get('value')
        cold_end = symbols.get('__xpp_cold_text_end', {}).get('value')
        text_end = symbols.get('__xpp_data_text_end', {}).get('value')
        zero_section = sections.get(DATA_REGION_ZERO_SECTION)
        after = cold_range[1] if cold_range else ro_end
        if (ro_end is None or text_end != data_text_range[1]
                or after is None or data_text_range[0] < after
                or (zero_section and zero_section['size'] and data_text_range[1] > zero_section['address'])):
            raise ValueError('Data text must link after the data region read-only part (and cold text, when '
                             'present) and before its zero storage')
    inside = []
    for name, section in sections.items():
        if section['address'] < low + capacity and low < section['address'] + section['size']:
            if name != DATA_REGION_SECTION and name not in writable and name not in ('.x70mod.cold_text', DATA_TEXT_SECTION):
                raise ValueError(f'Section {name} links inside the data region {data["name"]}')
            inside.append((section['address'], name, section))
    content = bytearray(end - low)
    for address, name, section in sorted(inside):
        if not section['size']:
            continue
        if name == DATA_REGION_SECTION:
            if section['executable'] or section['writable'] or section['nobits']:
                raise ValueError(f'{DATA_REGION_SECTION} must hold initialized read-only data only '
                                 '(no code, writable or zero-initialized data)')
            if address != low:
                raise ValueError(f'{DATA_REGION_SECTION} does not span the linked data region')
        elif name == '.x70mod.cold_text':
            if not section['executable'] or section['writable'] or section['nobits']:
                raise ValueError('.x70mod.cold_text must hold initialized executable read-only code only')
        elif name == DATA_TEXT_SECTION:
            if not section['executable'] or section['writable'] or section['nobits']:
                raise ValueError('.x70mod.data_text must hold initialized executable read-only code only')
        elif section['executable'] or not section['writable']:
            raise ValueError(f'{name} must hold writable data only')
        if address + section['size'] > end:
            raise ValueError(f'{name} does not end inside the linked data region')
        payload = bytes(section['size']) if section['nobits'] else bytes(section['data'])
        if name in zero and any(payload):
            raise ValueError(f'{name} holds initialized data')
        content[address - low:address - low + len(payload)] = payload
    functions = function_symbols(elf_bytes, low, end)
    if cold_range is not None:
        functions -= function_symbols(elf_bytes, cold_range[0], cold_range[1])
    if data_text_range is not None:
        functions -= function_symbols(elf_bytes, data_text_range[0], data_text_range[1])
    if functions:
        raise ValueError(f'Function symbols link inside the data region {data["name"]}')
    return bytes(content), (low, end)


def check_no_branch_into(words, data_range, decode_branch):
    """No planned stock word may branch into the data-only region."""
    low, high = data_range
    for word in words:
        branch = decode_branch(word['new'], word['address'])
        if branch is not None and low <= branch['target'] < high:
            raise ValueError(f"{word['kind']} {word['name']} at 0x{word['address']:08x} branches into the "
                             f"data-only region at 0x{branch['target']:08x}")



def link_undefined(text):
    """Names in the linker's `undefined reference to` diagnostics, in report order."""
    names = []
    for line in text.splitlines():
        if 'undefined reference to' not in line:
            continue
        name = line.split('undefined reference to', 1)[1].strip().strip('`\'",')
        name = name.split('`')[0].strip('\'"')
        if name and name not in names:
            names.append(name)
    return names


def check_entry_points(words, starts, region, text, decode_branch):
    """Stock code may enter mod code only at watched function starts: every planned
    word whose new value branches into the region, and every data word placed
    inside .text, must land exactly on a FUNC symbol. `text` is (start, end)."""
    low, high = region
    text_low, text_end = text
    for word in words:
        if word['kind'] == 'card-word':
            continue
        address, new = word['address'], word['new']
        branch = decode_branch(new, address)
        if branch is not None and low <= branch['target'] < high and branch['target'] not in starts:
            raise ValueError(f"{word['kind']} {word['name']} at 0x{address:08x} branches into the mod "
                             f"region at 0x{branch['target']:08x}, which is not a function start")
        if word['kind'] == 'word' and text_low <= new < text_end and (new & 1 or new not in starts):
            raise ValueError(f"word {word['name']} at 0x{address:08x} places 0x{new:08x} inside .text, "
                             f"which is not a function start")
