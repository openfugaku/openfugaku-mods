"""X-Processor Pro runtime artifacts for FujiMod's shared runtime installer.

A runtime build links a self-contained image that the host places later: the
control stub, the mods and their init/fini tables. Stock hooks are refused by
default; an explicit emulator-only target profile admits one reviewed site. The
artifact is the shared `RuntimeImage` contract (`decomp/tools/runtime_artifact.py`
-> FujiMod `crates/runtime-install`), not a new image or relocation format.

Layout (target `runtime` profile in `decomp/mods/targets/<firmware>.json`):

    base + 0        control stub (`x70mod_control` at offset 0), mod code,
                    .rodata and the words/inits/finis tables; the whole first
                    page is the immutable prefix (`code_size`)
    base + page     `.x70mod.shared`: `x70mod_state` first, then mod state
    ...             .data and .bss (materialized as zeros) up to the capacity

The X-T20's `0x40000000` alias is normal-uncached and read-only, so the image
links `.x70mod.shared` at its own low address and the stub writes cached
memory (`decomp/mods/lib/runtime_armv7a.S`, read alias 0, MPIDR Aff0 core id).

Links with the pinned `xprocessor-pro-mods` profile (Arm GNU 13.2.Rel1) plus
`-mword-relocations` and `ld --emit-relocs`: address constants become ABS32
literals, which the shared relocation engine relocates; MOVW/MOVT image
relocations, linker veneers and GOT entries are refused. The compiler is never
downloaded or provisioned here.

    python -m tools.sd_boot.xpp_runtime xt20-211 decomp/mods/NAME OUT

No camera I/O.
"""
from __future__ import annotations

import io
import json
from pathlib import Path
import struct

from tools import firmware_registry as registry
from . import xpp_mods
from .image import sha

from decomp.tools import mod_sd_card_a7, mod_xpp  # noqa: E402  the X-Processor Pro builder backend (decomp/tools/mod_xpp.py)

RUNTIME_MOD = 'xpp-runtime'
INIT_MOD = 'xpp-init'
IMAGE_ONLY_KINDS = (1, 2, 3, 4, 5, 8, 9, 12)
TABLE_KINDS = (10,)
# R_ARM_ABS32 / R_ARM_TARGET1 are absolute words; R_ARM_REL32, R_ARM_CALL,
# R_ARM_JUMP24 move with the image; R_ARM_V4BX carries no address.
SUPPORTED_RELOCATIONS = {2: 'abs32', 38: 'abs32', 3: 'rel32', 28: 'call', 29: 'jump24', 40: 'v4bx'}
REFUSED_RELOCATIONS = {43: 'movw', 44: 'movt'}


def linker_script(address, capacity, page, event_ranges):
    """Stub first, immutable first page, shared state at base+page, then data/bss."""
    state = address + page
    limit = address + capacity
    return f"""ENTRY(__x70mod_region_start)
SECTIONS {{
  .text {address:#x} : {{ __x70mod_region_start = .; KEEP(*(.text.x70mod_runtime)) *(.text .text.*) }}
  .rodata : {{ {event_ranges} *(.rodata .rodata.*) }}
  . = ALIGN({page});
  __x70mod_code_end = .;
  .x70mod.shared : {{ KEEP(*(.x70mod.shared.x70mod_runtime)) *(.x70mod.shared .x70mod.shared.*) }}
  .data : {{ *(.data .data.*) }}
  .bss : {{ *(.bss .bss.* COMMON) . = ALIGN(4); }}
  __x70mod_region_end = .;
  .x70mod.hooks 0x7f000000 : {{ KEEP(*(.x70mod.hooks)) }}
  .x70mod.strings : {{ KEEP(*(.x70mod.strings)) }}
  .unexpected : {{ *(.glue_7*) *(.vfp11_veneer) *(.v4_bx) *(.iplt) *(.rel.iplt) *(.igot.plt) *(.got*) }}
  /DISCARD/ : {{ *(.comment) *(.note.GNU-stack) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) }}
}}
ASSERT(SIZEOF(.unexpected) == 0, "runtime build has linker stubs or a GOT");
ASSERT(__x70mod_code_end <= {state:#x}, "runtime immutable page overflow");
ASSERT(ADDR(.x70mod.shared) == {state:#x}, "runtime state is not at base+page");
ASSERT(SIZEOF(.x70mod.shared) > 0, "runtime build has no shared state");
ASSERT(__x70mod_region_end <= {limit:#x}, "runtime image exceeds the capacity");
"""


def runtime_profile(target, firmware_id):
    """The target's runtime geometry and stub facts, checked against the firmware."""
    profile = target.get('runtime')
    if not profile:
        raise ValueError(f'{firmware_id} has no runtime profile in its mod target')
    entry = registry.load(firmware_id)
    if entry['cpu']['arch'] != 'arm32':
        raise ValueError('runtime artifacts require an ARM32 firmware')
    address, capacity, page = (xpp_mods.number(profile[key]) for key in ('address', 'capacity', 'page_size'))
    alignment = xpp_mods.number(profile['alignment'])
    source = registry.ROOT / profile['source']
    if not source.is_file():
        raise ValueError(f'runtime profile source is missing: {source}')
    if not (address and capacity and page and alignment):
        raise ValueError('runtime profile needs an address, capacity, page size and alignment')
    if address % page or alignment % page or capacity % page or capacity < 2 * page:
        raise ValueError('runtime address, alignment, capacity and page must be page multiples')
    if alignment > page:
        raise ValueError('runtime alignment cannot exceed its page size')
    if not 0 <= xpp_mods.number(profile['core']) <= 0xff:
        raise ValueError('runtime profile core id must be a low-byte core index')
    if xpp_mods.number(profile['read_alias']) != 0:
        raise ValueError('runtime_armv7a.S writes cached memory: read_alias must be 0')
    return dict(address=address, capacity=capacity, page=page, alignment=alignment,
                source=source, source_name=profile['source'],
                core=xpp_mods.number(profile['core']),
                read_alias=xpp_mods.number(profile['read_alias']),
                words_capacity=xpp_mods.number(profile.get('words_capacity', 1)),
                finis_capacity=xpp_mods.number(profile.get('finis_capacity', 1)),
                init_stack_size=xpp_mods.number(profile['init_stack_size']),
                name=profile.get('name', 'runtime'))


def relocation_kinds(elf_bytes, address, end):
    """Count relocations in the image and refuse kinds the shared artifact cannot carry."""
    from elftools.elf.elffile import ELFFile
    from elftools.elf.relocation import RelocationSection
    elf = ELFFile(io.BytesIO(elf_bytes))
    counts, refused = {}, []
    for relocations in elf.iter_sections():
        if not isinstance(relocations, RelocationSection):
            continue
        target = elf.get_section(relocations['sh_info'])
        if target.name in ('.x70mod.hooks', '.x70mod.strings'):
            continue
        if not target['sh_flags'] & 2 or not address <= target['sh_addr'] < end:
            continue
        if relocations.is_RELA():
            raise ValueError('runtime artifacts require ARM REL relocations')
        for relocation in relocations.iter_relocations():
            kind = relocation['r_info_type']
            if kind in REFUSED_RELOCATIONS:
                raise ValueError(
                    f'MOVW/MOVT image relocations are not supported: {REFUSED_RELOCATIONS[kind]} '
                    f'at {target.name}+0x{relocation["r_offset"] - target["sh_addr"]:x}')
            if kind not in SUPPORTED_RELOCATIONS:
                raise ValueError(f'unsupported runtime relocation kind {kind} in {target.name}')
            counts[SUPPORTED_RELOCATIONS[kind]] = counts.get(SUPPORTED_RELOCATIONS[kind], 0) + 1
    return counts


def _owner_by_symbol(mod, objects):
    """Global symbol name -> object's manifest name, for accurate provenance."""
    owners = {}
    for name, path in objects:
        for symbol in mod.read_elf(path.read_bytes())['symbols']:
            owners.setdefault(symbol, name)
    return owners


def _manifest_symbols(elf, address, end, owners, default):
    symbols = []
    for name, symbol in sorted(elf['symbols'].items(), key=lambda item: item[1]['value']):
        section = elf['sections'].get(symbol['section'])
        if section is None or not address <= symbol['value'] < end:
            continue
        entry = dict(name=name, mod=owners.get(name, default), address=f"0x{symbol['value']:08x}")
        if symbol['type'] == 'STT_FUNC' or (symbol['type'] == 'STT_NOTYPE' and section['executable']):
            symbols.append(dict(entry, size=symbol['size']))
        elif symbol['type'] == 'STT_OBJECT':
            load = section['lma'] + symbol['value'] - section['address']
            symbols.append(dict(entry, load_address=f"0x{load:08x}", size=symbol['size'],
                                section=symbol['section']))
    return symbols


def verify_linked_runtime(elf_bytes, *, target, profile, cpu, flags, nonce, selection,
                          libraries, owners, record_owners, object_summaries, mod,
                          hook_profile=None):
    """Check one offline link, fill its runtime tables, and describe its artifact."""
    address, capacity, page = profile['address'], profile['capacity'], profile['page']
    elf = mod.read_elf(elf_bytes)
    sections, symbols = elf['sections'], elf['symbols']
    if '__x70mod_region_end' not in symbols:
        raise ValueError('runtime link did not define the region end')
    end = symbols['__x70mod_region_end']['value']
    if not address < end <= address + capacity:
        raise ValueError(f'runtime region 0x{address:08x}..0x{end:08x} exceeds its capacity')
    if '.x70mod.shared' not in sections or sections['.x70mod.shared']['address'] != address + page:
        raise ValueError('runtime shared state is not at base+page')
    for name, section in sections.items():
        if name in ('.x70mod.shared', '.data', '.bss'):
            if section['address'] < address + page:
                raise ValueError(f'writable section {name} is inside the immutable page')
        elif section['address'] < address + page and not name.startswith(('.text', '.rodata')):
            raise ValueError(f'section {name} is not part of the immutable code page')
    region = bytearray(end - address)
    for name in ('.text', '.rodata', '.x70mod.shared', '.data', '.bss'):
        section = sections.get(name)
        if section is None:
            continue
        if section['address'] < address or section['address'] + section['size'] > end:
            raise ValueError(f'{name} is linked outside the runtime image')
        if section['nobits']:
            continue
        offset = section['address'] - address
        region[offset:offset + section['size']] = section['data']

    hooks = sections.get('.x70mod.hooks')
    strings = sections.get('.x70mod.strings', dict(address=0, data=b''))
    records = mod.parse_records((hooks['address'], hooks['data']),
                                (strings['address'], strings['data']), record_owners) if hooks else []
    runtime_words = []
    if hook_profile is None:
        unsupported = sorted({mod.KINDS[r['kind']] for r in records if r['kind'] in IMAGE_ONLY_KINDS})
        if unsupported:
            raise ValueError('runtime artifacts support no stock hooks or overrides yet: '
                             + ', '.join(unsupported))
    else:
        stock_records = [record for record in records if record['kind'] not in TABLE_KINDS]
        if len(stock_records) != 1:
            raise ValueError('hook profile requires exactly one stock hook record')
        hook = stock_records[0]
        if (hook['kind'] != 5 or hook['address'] != hook_profile.address
                or hook['expected'] != hook_profile.old or hook['name'] != hook_profile.handler):
            raise ValueError('runtime hook record differs from the selected exact profile')
        from elftools.elf.elffile import ELFFile
        linked_elf = ELFFile(io.BytesIO(elf_bytes))
        handler_symbol = next((symbol for table in linked_elf.iter_sections()
                               if table['sh_type'] in ('SHT_SYMTAB', 'SHT_DYNSYM')
                               for symbol in table.iter_symbols()
                               if symbol.name == hook_profile.handler
                               and symbol['st_info']['type'] == 'STT_FUNC'
                               and symbol['st_shndx'] not in ('SHN_UNDEF', 'SHN_COMMON')),
                              None)
        if handler_symbol is None:
            raise ValueError('profile handler is not a defined ELF function')
        handler_address = int(handler_symbol['st_value'])
        handler_section = linked_elf.get_section(handler_symbol['st_shndx'])
        if (hook['value'] != handler_address or handler_address & 3
                or not address <= handler_address < address + page
                or not handler_section['sh_flags'] & 4):
            raise ValueError('profile handler is not the declared function in the immutable code page')
        stock_image, _, _ = xpp_mods.base_image(target['firmware'])

        def read_stock_word(site):
            if site & 3 or site < 0 or site + 4 > len(stock_image.data):
                raise ValueError(f'profile hook site {site:#x} is outside the stock firmware image')
            return struct.unpack_from('<I', stock_image.data, site)[0]

        if read_stock_word(hook_profile.address) != hook_profile.old:
            raise ValueError('profile hook site differs from the exact stock firmware word')
        names_by_address = {xpp_mods.number(value): name
                            for name, value in target.get('symbols', {}).items()}
        runtime_words = mod.plan_words(records, [], read_stock_word,
                                       lambda site: names_by_address.get(site, f'{site:#x}'))
        if len(runtime_words) != 1:
            raise ValueError('hook profile did not plan exactly one stock word write')
    boot_inits = mod.boot_subscriptions(elf_bytes, object_summaries, 4)
    finis = mod.plan_finis(records, boot_inits)
    data, patches, init_offsets = mod.fini_layout(elf, address, bytes(region), finis)
    for at, payload in patches:
        elf_bytes = mod.patch_elf(elf_bytes, at, payload)
    data, patches, runtime_block = mod.runtime_layout(
        elf, address, data, runtime_words, nonce, boot_inits, init_offsets,
        profile['words_capacity'], finis,
        profile=dict(source=profile['source_name'], read_alias=profile['read_alias'],
                     core=profile['core'], page_size=page))
    for at, payload in patches:
        elf_bytes = mod.patch_elf(elf_bytes, at, payload)
    runtime_block['elf_sha256'] = sha(elf_bytes)
    runtime_block['relocations'] = dict(
        contract='shared RuntimeImage: absolute words (ABS32), calls and jumps; '
                 'no MOVW/MOVT image relocations', counts=relocation_kinds(elf_bytes, address, end))
    manifest_words = [dict(word, address=f"0x{word['address']:08x}", old=f"0x{word['old']:08x}",
                           new=f"0x{word['new']:08x}") for word in runtime_words]
    manifest = dict(target=target['firmware'], firmware_sha256=target['firmware_sha256'],
                    mode='runtime', arch='arm32', abi=target.get('abi', 'aapcs32-le'),
                    cpu=cpu.identifier, toolchain=cpu.toolchain, flags=flags,
                    mods=selection, libs=sorted(libraries), availability={}, overrides=[],
                    sections={},
                    region=dict(name=profile['name'], address=f'0x{address:08x}',
                                size=f'0x{capacity:x}', used=f'0x{len(data):x}',
                                alignment=profile['alignment']),
                    regions=[dict(name=profile['name'], file='region.bin', address=f'0x{address:08x}',
                                  size=len(data), sha256=sha(data),
                                  contents=[name for name in ('.text', '.rodata', '.x70mod.shared',
                                                              '.data', '.bss') if name in sections])],
                    words=manifest_words, inits=[dict(mod=i['mod'], name=i['name'], stage=i['stage'],
                                          address=f"0x{i['address']:08x}",
                                          **({'event': i['event'], 'subscriber': f"0x{i['subscriber']:08x}"}
                                             if 'event' in i else {})) for i in boot_inits],
                    finis=[dict(mod=f['mod'], name=f['name'], address=f"0x{f['address']:08x}")
                           for f in finis],
                    runtime=runtime_block,
                    symbols=_manifest_symbols(elf, address, end, owners, 'xpp-mod'),
                    live_safe=False,
                    live_safe_reasons=['Offline runtime profile: physical publication and the '
                                       'expanded boot-mode/persistent-write audit are unqualified.'],
                    tool_sha256={'xpp_runtime.py': sha(Path(__file__).read_bytes()),
                                 'xpp_mods.py': sha(Path(xpp_mods.__file__).read_bytes()),
                                 'mod_xpp.py': sha(Path(mod_xpp.__file__).read_bytes()),
                                 'mod_sd_card_a7.py': sha(Path(mod_sd_card_a7.__file__).read_bytes()),
                                 'runtime stub': sha(profile['source'].read_bytes()),
                                 'init.S': sha((mod_sd_card_a7.LIBS / 'startup/exr2/arch/arm32/init.S').read_bytes()),
                                 'xpp_hook.py': sha((Path(__file__).parents[1] /
                                                     'runtime_install/xpp_hook.py').read_bytes())},
                    hook_profile=None if hook_profile is None else hook_profile.identity())
    return data, elf_bytes, manifest


def write_runtime_artifact(output, data, elf_bytes, manifest):
    """Serialize a verified runtime image and its shared relocation metadata."""
    from decomp.tools import runtime_artifact

    (output / 'mods.elf').write_bytes(elf_bytes)
    (output / 'region.bin').write_bytes(data)
    runtime_artifact.prepare(output, manifest)
    if manifest.get('hook_profile'):
        from tools.runtime_install.xpp_hook import HookProfile
        facts = json.loads((output / 'runtime-image.json').read_text())
        HookProfile(**manifest['hook_profile']).check_image(
            facts, bytes(data), manifest['runtime']['code_size'])
    (output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    return manifest


def main(argv=None):
    import argparse
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('firmware')
    parser.add_argument('mods', type=Path, nargs='+')
    parser.add_argument('output', type=Path)
    parser.add_argument('--nonce', type=lambda value: int(value, 0))
    parser.add_argument('--hook-profile', help='select one emulator-only exact hook profile from the target')
    args = parser.parse_args(argv)
    from tools.sd_boot import xpp_mods

    print(json.dumps(xpp_mods.request_build(
        args.firmware, args.mods, args.output, mode='runtime', nonce=args.nonce,
        hook_profile=args.hook_profile), indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
