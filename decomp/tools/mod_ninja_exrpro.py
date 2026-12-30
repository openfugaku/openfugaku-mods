#!/usr/bin/env python3
"""EXR Processor Pro (X-Pro1) mod build: the deterministic, host-only core.

The X70 / EXR-II ARM32 image path (``mod_ninja._build_arm32``) and the xpp / xp4
SD-card path both assume a decomp unit: they take symbols and headers from
``mod.build.UNITS`` and ``build_graph.global_api``, and they require the X70
matching toolchain. The EXR Processor Pro has no decomp unit — its symbols are
only the located ``facts.json`` map — so it needs its own backend, the way
``mod_ninja_xpp`` is its own backend.

This module is the deterministic part of that backend: it admits an exrpro
target and resolves the complete build *plan* — CPU profile, mod region, the
located stock symbols a mod references, and the IMAGE SIZE hook site — from the
checked target and its stock bytes, with no compiler. The compile and link of
that plan with the ``exrpro-mods`` toolchain (``arm-embedded-7.3.1-armv7a``) is
the remaining step; it runs through the Ninja graph and is exercised in CI,
since the matching/ARM toolchains are not provisioned on every host.

The plan is what the compile/link step consumes, and it is fully testable on the
host, so the backend's correctness (admission, symbol provisioning, placement,
the verified hook word) does not depend on a local ARM build.
"""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
from decomp.tools import mod
from decomp.tools import stock_code
from decomp.tools import mod_image_size
from decomp.tools import mod_port
from decomp.tools import build_cpu
from decomp.tools import build_toolchain
from decomp.tools import mod_ninja_compile
from decomp.tools import mod_ninja_link

MOD_INCLUDE = ROOT / 'decomp/mods/include'

#: A target declares the EXR Processor Pro mods it builds under this key: a list
#: of ``{name, directory, sources, required_symbols, linker_script,
#: hook_sites}`` objects. The target owns the list the way it owns its
#: ``regions`` and ``symbol_map``, so the backend resolves a requested mod from
#: the checked target instead of a module constant, and a requested mod with no
#: entry is refused. ``sources`` are relative to ``directory``;
#: ``required_symbols`` name located stock functions the mod links against,
#: emitted as ``--defsym``; ``linker_script`` is the ``.ld.in`` with ``@REGION@``
#: substituted; ``hook_sites`` (optional) names the hook-sites contract the mod
#: consumes, absent for a mod with no stock hook.
#:
#: The key is ``required_symbols`` and NOT ``symbols``: ``mod_layers``'s
#: ``STOCK_DECLARATIONS`` reserves ``symbols`` for a generated stock package's
#: own declarations, and the layer gate refuses any manifest that uses it for
#: anything else.
MOD_LIST_KEY = 'exrpro_mods'

#: The one hook-sites contract this backend implements: the stock IMAGE SIZE
#: reader hook (``mod_image_size.xpro1_hook_sites``). A mod that declares it gets
#: the generated header below; a mod that does not builds no hook section.
HOOK_SITES_IMAGE_SIZE = 'image-size'
#: The generated header the IMAGE SIZE hook thunk includes.
HOOK_SITES_HEADER = 'shape_image_size_hook_sites.h'
#: The located stock function the IMAGE SIZE hook attaches to, and the name of
#: the linked ``.x70mod.hooks`` record.
IMAGE_SIZE_HOOK_FUNCTION = 'ui_setting_current_value'
HOOK_NAME = 'shape_image_size_current'


class ExrproTargetError(mod.ModError):
    """The target is not a well-formed EXR Processor Pro mod target."""


class ExrproModError(ExrproTargetError):
    """A requested mod has no usable exrpro build description on this target."""


#: The CPU profile new X-Pro1 mod code is compiled with. Soft float on a
#: Cortex-R4F, selected explicitly (never through ``build_cpu.for_firmware``,
#: which refuses EXR Processor Pro because there is no byte-matching profile).
CPU = 'exrpro-mods'


def admit(target):
    """Validate the shape of an EXR Processor Pro mod target (host only).

    Returns the target document unchanged when it is a well-formed exrpro
    target, or raises ``ExrproTargetError``. Mirrors the admission that
    ``mod_ninja.arm32_target_policy`` does for Cortex-R4 ports, for the backend
    the Cortex-R4 policy deliberately excludes.
    """
    if not isinstance(target, dict):
        raise ExrproTargetError('exrpro target must be a document')
    name = target.get('name')
    if not isinstance(name, str) or target.get('firmware') != name:
        raise ExrproTargetError('exrpro target name and firmware must match')
    if target.get('settings_processor') != 'exrpro':
        raise ExrproTargetError(f'{name}: settings_processor must be exrpro')
    if target.get('cpu') != CPU:
        raise ExrproTargetError(f'{name}: exrpro mods compile with the {CPU} profile')
    if target.get('unit') != 'main':
        raise ExrproTargetError(f'{name}: EXR Processor Pro stock unit is main')
    if target.get('backend') not in (None, 'exrpro'):
        raise ExrproTargetError(f'{name}: exrpro is not a {target["backend"]} backend')
    if not target.get('symbol_map'):
        raise ExrproTargetError(f'{name}: exrpro target needs a located symbol map')
    try:
        regions = list(mod.target_regions(target))
    except mod.ModError as error:
        raise ExrproTargetError(f'{name}: exrpro target needs at least one mod region') from error
    if not regions:
        raise ExrproTargetError(f'{name}: exrpro target needs at least one mod region')
    if CPU not in build_cpu.PROFILES:
        raise ExrproTargetError(f'{CPU} profile is not registered')
    return target


def _mod_declaration(target_name, entry):
    """Validate and normalise one target-declared exrpro mod (host only)."""
    if not isinstance(entry, dict):
        raise ExrproModError(f'{target_name}: an {MOD_LIST_KEY} entry must be an object')
    name = entry.get('name')
    if not isinstance(name, str) or not name:
        raise ExrproModError(f'{target_name}: an {MOD_LIST_KEY} entry needs a name')
    directory = entry.get('directory')
    if not isinstance(directory, str) or not directory or Path(directory).is_absolute():
        raise ExrproModError(f'{name}: exrpro mod directory must be a repository-relative path')
    sources = entry.get('sources')
    if (not isinstance(sources, list) or not sources
            or any(not isinstance(source, str) or not source for source in sources)):
        raise ExrproModError(f'{name}: exrpro mod sources must be a non-empty list of names')
    required_symbols = entry.get('required_symbols', [])
    if (not isinstance(required_symbols, list)
            or any(not isinstance(symbol, str) or not symbol for symbol in required_symbols)):
        raise ExrproModError(f'{name}: exrpro mod required_symbols must be a list of names')
    linker_script = entry.get('linker_script')
    if not isinstance(linker_script, str) or not linker_script:
        raise ExrproModError(f'{name}: exrpro mod needs a linker_script')
    hook_sites = entry.get('hook_sites')
    if hook_sites is not None and hook_sites != HOOK_SITES_IMAGE_SIZE:
        raise ExrproModError(f'{name}: unknown exrpro hook-sites contract {hook_sites!r}')
    if hook_sites == HOOK_SITES_IMAGE_SIZE and IMAGE_SIZE_HOOK_FUNCTION not in required_symbols:
        raise ExrproModError(
            f'{name}: the IMAGE SIZE hook needs the located symbol {IMAGE_SIZE_HOOK_FUNCTION}')
    return dict(name=name, directory=directory, sources=tuple(sources),
                required_symbols=tuple(required_symbols),
                linker_script=linker_script, hook_sites=hook_sites)


def mods(target):
    """The EXR Processor Pro mods a target declares, validated (host only).

    Returns the target's ordered ``exrpro_mods`` (each a normalised declaration),
    or raises ``ExrproModError`` when the list is missing, empty or malformed.
    """
    name = target.get('name')
    declared = target.get(MOD_LIST_KEY)
    if declared is None:
        raise ExrproModError(f'{name}: exrpro target declares no mods ({MOD_LIST_KEY})')
    if not isinstance(declared, list) or not declared:
        raise ExrproModError(f'{name}: {MOD_LIST_KEY} must be a non-empty list')
    entries = [_mod_declaration(name, entry) for entry in declared]
    names = [entry['name'] for entry in entries]
    if len(set(names)) != len(names):
        raise ExrproModError(f'{name}: duplicate exrpro mod names')
    directories = [entry['directory'] for entry in entries]
    if len(set(directories)) != len(directories):
        raise ExrproModError(f'{name}: duplicate exrpro mod directories')
    return tuple(entries)


def resolve_mod(target, spec=None):
    """The declared exrpro mod a request ``spec`` names.

    ``spec`` is a declared mod name, with or without its ``-exrpro``, the port directory (absolute, or relative to
    the checkout), or ``None``/empty for the target's first declared mod. An
    unmatched spec raises ``ExrproModError``, naming it and the target, so a mod
    with no exrpro description is refused clearly rather than built wrong.
    """
    entries = mods(target)
    if spec in (None, ''):
        return entries[0]
    requested = Path(str(spec))
    absolute = requested if requested.is_absolute() else ROOT / requested
    try:
        absolute = absolute.resolve()
    except OSError:  # a path that does not exist yet still matches by name below
        absolute = absolute.absolute()
    for entry in entries:
        directory = (ROOT / entry['directory']).resolve()
        keys = {entry['name'], entry['directory'], entry['name'].removesuffix('-exrpro')}
        if absolute == directory or str(spec) in keys:
            return entry
    declared = ', '.join(entry['name'] for entry in entries)
    raise ExrproModError(
        f"{target.get('name')}: mod {str(spec)!r} has no exrpro description (declared: {declared})")


def _located_symbol(rows, name):
    row = rows.get(name)
    if not isinstance(row, dict) or row.get('kind') != 'function':
        raise ExrproTargetError(f'exrpro target symbol {name} is not a located function')
    address = row.get('other_address')
    try:
        return int(address, 0) if isinstance(address, str) else int(address)
    except (TypeError, ValueError) as error:
        raise ExrproTargetError(f'exrpro target symbol {name} has no address') from error


def _resolve(target_name, spec=None):
    """Load a target and the exrpro mod its request names (host only)."""
    target, stocks, rows, _ = mod_port.load_target(target_name)
    admit(target)
    return target, stocks, rows, resolve_mod(target, spec)


def _plan(target_name, target, stocks, rows, declaration):
    """The deterministic plan of one declared mod on a checked target."""
    profile = build_cpu.PROFILES[CPU]
    region_lo, region_size, region = next(iter(mod.target_regions(target)))
    symbols = {name: _located_symbol(rows, name) for name in declaration['required_symbols']}

    plan = dict(
        target=target_name,
        mod=declaration['name'],
        cpu=CPU,
        toolchain=profile.toolchain,
        flags=profile.flags,
        unit=target['unit'],
        settings_processor=target['settings_processor'],
        region=dict(name=region['name'], address=region_lo, size=region_size),
        uncached_alias=int(str(target.get('uncached_alias', '0x0')), 0),
        symbols=symbols,
    )
    if declaration['hook_sites'] == HOOK_SITES_IMAGE_SIZE:
        target_read = stock_code.reader([(item['base'], item['data']) for item in stocks])
        hook_sites = mod_image_size.xpro1_hook_sites(target, rows, target_read)
        plan['hook_sites'] = dict(
            function=IMAGE_SIZE_HOOK_FUNCTION,
            function_address=symbols[IMAGE_SIZE_HOOK_FUNCTION],
            hook_offset=hook_sites['hook_offset'],
            hook_address=hook_sites['target']['hook_address'],
            expected_word=hook_sites['expected_word'],
            return_offset=hook_sites['return_offset'],
            return_address=hook_sites['target']['return_address'],
            state_pointer=hook_sites['state_pointer'])
    return plan


def plan(target_name, spec=None):
    """Resolve the full, deterministic exrpro mod build plan for a firmware.

    ``spec`` names one of the target's declared mods (by name or port directory);
    the target's first declared mod is chosen when it is omitted. No compiler
    runs. The returned plan is what the Ninja compile/link step consumes: the
    CPU profile and toolchain, the mod region, the located stock symbols the mod
    links against, and (for an IMAGE SIZE hook mod) the verified hook site.
    """
    return _plan(target_name, *_resolve(target_name, spec))


def _write_if_changed(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.is_file() or path.read_text() != text:
        path.write_text(text)
    return path


def build(target_name, spec=None, *, root=None):
    """Compile and link one declared exrpro mod into its mod region.

    Resolves the plan and the named mod's declaration, generates its hook-sites
    header (when it declares one), compiles its freestanding sources with the
    exrpro-mods toolchain, and links them at the region base with its located
    stock symbols supplied as ``--defsym`` from the symbol map. Returns
    ``(plan, LinkResult)``. The matching/ARM toolchains are provisioned on hosts
    that have the CI artifacts; where they are absent the recipe layer raises
    while provisioning, so callers gate on availability.
    """
    target, stocks, rows, declaration = _resolve(target_name, spec)
    build_plan = _plan(target_name, target, stocks, rows, declaration)
    directory = (ROOT / declaration['directory']).resolve()
    root = Path(root or (mod.ROOT / '.tools/mod-ninja-exrpro' / target_name)).resolve()
    include = root / 'include'
    header = None
    if 'hook_sites' in build_plan:
        header = _write_if_changed(include / HOOK_SITES_HEADER,
                                   mod_image_size._xpro1_hook_sites_header(build_plan['hook_sites']))

    toolchain = build_toolchain.resolve('arm-embedded-7.3.1-armv7a', mod.ROOT,
                                        build_toolchain.native_root(mod.ROOT))
    flags = (*build_plan['flags'].split(), f'-I{MOD_INCLUDE}', f'-I{include}')
    inputs = (header,) if header is not None else ()
    objects = tuple(
        mod_ninja_compile.build_object(
            mod_ninja_compile.ObjectEdge(Path(toolchain.cc), (directory / source).resolve(),
                                           flags, inputs=inputs),
            root=root)
        for source in declaration['sources'])

    script = _write_if_changed(
        root / f"image_size-{build_plan['region']['address']:08x}.ld",
        (directory / declaration['linker_script']).read_text().replace(
            '@REGION@', f"0x{build_plan['region']['address']:08x}"))
    result = mod_ninja_link.build(
        mod_ninja_link.LinkEdge(
            Path(toolchain.ld), script.resolve(), objects,
            symbols=dict(build_plan['symbols']), flags=('--gc-sections', '--no-undefined'),
            inputs=(script.resolve(),)),
        root=root)
    return build_plan, result


def _arm_branch_word(site, target):
    """Encode an A32 unconditional branch from ``site`` to ``target``."""
    offset = target - (site + 8)
    if offset % 4 or not -(1 << 25) <= offset < (1 << 25):
        raise ExrproTargetError(f'branch {site:#x} -> {target:#x} is outside A32 range')
    return 0xea000000 | ((offset >> 2) & 0x00ffffff)


def _elf_sections(elf_path):
    import io
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(io.BytesIO(Path(elf_path).read_bytes()))
    out = {}
    for section in elf.iter_sections():
        if section['sh_flags'] & 0x2 or section.name.startswith('.x70mod'):  # SHF_ALLOC
            out[section.name] = (section['sh_addr'], section['sh_size'], section.data())
    return out


def build_generation(request, *, root=None, jobs=None):
    """mod_ninja.build()'s exrpro backend route: compile, link, emit a generation.

    Resolves the one mod the request names (or the target's first declared mod)
    from the target's ``exrpro_mods``; a request naming no declared mod is
    refused. Returns a generation directory holding ``region.bin`` (the bytes to
    place at the region base) and ``manifest.json`` describing the placement and
    the verified INSN word-write: the stock IMAGE SIZE case word replaced by a
    branch to the thunk. The stock word is checked against the mapped firmware
    bytes before it is recorded as the write's ``old``.
    """
    if request.mode != 'image':
        raise ExrproTargetError('the exrpro backend builds image mode')
    target_name = request.target
    target, stocks, rows, _ = mod_port.load_target(target_name)
    admit(target)
    requested = [str(spec) for spec in request.specs]
    if len(requested) > 1:
        raise ExrproModError(f'{target_name}: the exrpro backend builds one mod region at a time')
    declaration = resolve_mod(target, requested[0] if requested else None)

    build_plan, linked = build(target_name, declaration['name'], root=root)
    if 'hook_sites' not in build_plan:
        raise ExrproModError(
            f"{declaration['name']}: the exrpro backend emits a generation only for a mod "
            f'with a {HOOK_SITES_IMAGE_SIZE!r} hook_sites contract')
    stock_read = stock_code.reader([(item['base'], item['data']) for item in stocks])

    sections = _elf_sections(linked.elf)
    region_lo = build_plan['region']['address']
    region_size = build_plan['region']['size']
    image = bytearray()
    placed = []
    for name, (lma, size, data) in sorted(sections.items(), key=lambda kv: kv[1][0]):
        if name.startswith('.x70mod') or size == 0:
            continue
        if not region_lo <= lma <= lma + size <= region_lo + region_size:
            raise ExrproTargetError(f'section {name} at {lma:#x}+{size:#x} is outside the region')
        image.extend(b'\0' * (lma - region_lo - len(image)))
        image.extend(data)
        placed.append(dict(name=name, address=f'0x{lma:08x}', size=size))

    hook_section = sections.get('.x70mod.hooks')
    if not hook_section:
        raise ExrproTargetError('linked exrpro mod has no .x70mod.hooks record')
    import struct
    words = struct.unpack('<%dI' % (hook_section[1] // 4), hook_section[2])
    kind, site, thunk, expected, _name = words[:5]
    if kind != 5:
        raise ExrproTargetError(f'exrpro hook record is kind {kind}, not INSN')
    stock_word = int.from_bytes(stock_read(site, 4), 'little')
    if stock_word != expected:
        raise ExrproTargetError(
            f'stock word at {site:#x} is {stock_word:#010x}, not the expected {expected:#010x}')
    new_word = _arm_branch_word(site, thunk)
    write = dict(address=f'0x{site:08x}', old=f'0x{stock_word:08x}', new=f'0x{new_word:08x}',
                 kind='insn', mod=declaration['name'], name=HOOK_NAME,
                 symbol=build_plan['hook_sites']['function'], thunk=f'0x{thunk:08x}')

    generation = Path(root or (mod.ROOT / '.tools/mod-ninja-exrpro' / target_name)).resolve() / 'generation'
    generation.mkdir(parents=True, exist_ok=True)
    (generation / 'region.bin').write_bytes(bytes(image))
    manifest = dict(
        backend='exrpro', target=target_name,
        firmware_sha256=target['firmware_sha256'], mode='image',
        mods=[declaration['name']],
        region=dict(address=f'0x{region_lo:08x}', size=f'0x{region_size:x}',
                    used=f'0x{len(image):x}', name=build_plan['region']['name'],
                    file='region.bin', sections=placed),
        words=[write],
        symbols={name: f'0x{address:08x}' for name, address in build_plan['symbols'].items()},
        elf=str(linked.elf))
    _write_if_changed(generation / 'manifest.json', json.dumps(manifest, indent=2) + '\n')
    return generation


if __name__ == '__main__':
    import argparse

    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('target')
    parser.add_argument('--mod', dest='spec', default=None,
                        help="a mod the target declares (name or port directory); defaults to the first")
    parser.add_argument('--link', action='store_true', help='compile and link, not just plan')
    args = parser.parse_args()
    if args.link:
        resolved_plan, linked = build(args.target, args.spec)
        print(json.dumps(dict(plan=resolved_plan, elf=str(linked.elf)), indent=2))
    else:
        print(json.dumps(plan(args.target, args.spec), indent=2))
