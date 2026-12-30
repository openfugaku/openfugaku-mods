"""Refuse in under a second when a build or walkthrough would fail late.

Each problem names the command that fixes it: the project interpreter, a built
native extension, and each registered firmware's update, boot ROM and cfgdata
(or cfgdata RAM capture) materialized from Git LFS.
"""
from pathlib import Path
import json
import re
import sys
import subprocess

ROOT = Path(__file__).resolve().parents[2]
PUBLIC = ROOT/'fujimod'
NATIVE = PUBLIC/'bindings/python/python/fujimod/_native.abi3.so'
REBUILD = 'mise exec -- .venv/bin/python -m tools.workspace.fujimod_packages python'
LFS_POINTER = b'version https://git-lfs.github.com/spec/v1'


def update_file_paths(firmware_ids=()):
    """Registered update files every build reads, including the shared mod reference."""
    from tools import firmware_registry as registry
    entries = (registry.load(firmware_id) for firmware_id in dict.fromkeys((*firmware_ids, 'x70-110')))
    return list(dict.fromkeys(str(copy.relative_to(ROOT)) if (copy := registry.stored_copy(entry, root=ROOT))
                              else entry['source']['path'] for entry in entries))


def firmware_input_paths(firmware_ids=()):
    """Registered stock inputs, including the shared mod reference."""
    from tools import firmware_registry as registry
    paths = []
    for firmware_id in dict.fromkeys((*firmware_ids, 'x70-110')):
        entry = registry.load(firmware_id)
        source = entry['source']
        rom = entry.get('boot_rom')
        paths += [source.get('storage', source)['path'],
                  *([rom['source']['path']] if rom else []),
                  *(entry['paths'][key] for key in ('cfgdata', 'cfgdata_ram') if key in entry.get('paths', {}))]
    return list(dict.fromkeys(paths))


def input_path(root, name):
    """Require a checkout-local input without symlinked files or parents."""
    relative = Path(name)
    if (relative.is_absolute() or '..' in relative.parts or str(relative) != name
            or any(char in name for char in '*?[') or name.startswith('-')):
        raise RuntimeError(f'Unsafe offline input path: {name}')
    target = root / relative
    for component in (target, *target.parents):
        if component.is_symlink():
            raise RuntimeError(f'Offline input must not use a symlink: {component}')
        if component == root:
            break
    return target


def mapped_firmware_inputs(firmware_ids):
    """Selected mod-port units: {path: (sha256, size)}, with None for manifests.

    Registry parsing checks each manifest's source and unit. Keep every
    section identity, including shared nonexecutable descriptors, for a
    single streaming verification in materialize_inputs on every preflight.
    """
    from tools import firmware_registry as registry
    inputs = {}
    for firmware_id in dict.fromkeys((*firmware_ids, 'x70-110')):
        entry = registry.load(firmware_id)
        target_file = input_path(registry.ROOT, f'decomp/mods/targets/{firmware_id}.json')
        target = json.loads(target_file.read_text())
        if (target.get('firmware') != firmware_id
                or target.get('firmware_sha256') != entry['source']['sha256']):
            raise RuntimeError(f'{target_file}: target firmware identity differs from registry')
        # The same declared units mod_port.load_target reads; no per-body list.
        units = target.get('stock_units', ['main'])
        if (not isinstance(units, list) or 'main' not in units
                or any(not isinstance(unit, str) for unit in units)
                or len(set(units)) != len(units)):
            raise RuntimeError(f'{target_file}: stock_units must contain main and unique unit names')
        for unit in units:
            directory = registry.unit_path(entry, 'mapped', unit)
            name = str((directory / 'manifest.json').relative_to(registry.ROOT))
            manifest_path = input_path(registry.ROOT, name)
            manifest = registry.mapped_manifest(entry, unit=unit, verify_sizes=False)
            if manifest.get('firmware_id', firmware_id) != firmware_id or not manifest.get('sections'):
                raise RuntimeError(f'{manifest_path}: wrong firmware or empty mapped sections')
            inputs[name] = None
            unpack = entry['unpack']
            raw = next((spec for spec in unpack.get('raw_units', []) if spec['name'] == unit), None)
            overlays = unpack.get('overlays', {})
            overlay = next((spec for spec in overlays.get('units', []) if spec['name'] == unit), None)
            lazy = next((spec for spec in registry.lazy_streams(entry) if spec['name'] == unit), None)
            records = {}
            if lazy is not None:
                records[unit] = (lazy['sha256'], lazy['decoded_size'])
            elif raw is not None:
                records[unit] = (raw['sha256'], registry.number(raw['initialized_size']))
            elif overlay is not None:
                records[unit] = (overlay['sha256'], registry.number(overlay['size']))
                records['overlay-descriptors'] = (overlays['sha256'], registry.number(overlays['size']))
            required_names = set(records)
            if unit == 'main' and unpack.get('streams'):
                required_names = {spec['name'] for spec in unpack['streams'] if spec.get('executable')}
                required_names.update(spec['name'] for spec in unpack.get('raw_regions', []))
            section_names = set()
            for section in manifest['sections']:
                section_name = section['name']
                if (not isinstance(section_name, str)
                        or not re.fullmatch(r'[A-Za-z0-9_.-]+', section_name)
                        or section_name in section_names):
                    raise RuntimeError(f'{manifest_path}: invalid or duplicate section name')
                section_names.add(section_name)
                # Registry-generated overlays share one resident descriptor file.
                parent = (registry.path(entry, 'mapped') if section_name == 'overlay-descriptors'
                          else directory)
                expected_path = str((parent / f'{section_name}.bin').relative_to(registry.ROOT))
                if section['file'] != expected_path:
                    raise RuntimeError(f'{manifest_path}: mapped section path mismatch: {section["file"]}')
                input_path(registry.ROOT, expected_path)
                identity = section['sha256'], section['size']
                if (not isinstance(identity[0], str) or not re.fullmatch(r'[0-9a-f]{64}', identity[0])
                        or type(identity[1]) is not int or identity[1] < 0):
                    raise RuntimeError(f'{manifest_path}: invalid mapped section identity')
                if section_name in records and records[section_name] != identity:
                    raise RuntimeError(f'{manifest_path}: mapped identity differs from registry: {expected_path}')
                if expected_path in inputs and inputs[expected_path] != identity:
                    raise RuntimeError(f'{manifest_path}: conflicting section identities: {expected_path}')
                inputs[expected_path] = identity
            if required_names and required_names != section_names:
                raise RuntimeError(f'{manifest_path}: mapped sections differ from registered unit')
    return inputs


def active_package_problem(root, kind):
    """A restored package belongs to this exact, unmodified public revision."""
    active = Path(root) / '.tools/fujimod-packages' / kind / 'active'
    if not active.is_symlink():
        return None
    public = Path(root) / 'fujimod'
    commit = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=public, text=True).strip()
    if not active.is_dir() or not active.resolve().is_relative_to(active.parent / commit):
        return f'The installed FujiMod {kind} package differs from the current revision'
    if subprocess.check_output(['git', 'status', '--porcelain', '--ignore-submodules=none'], cwd=public):
        return f'The FujiMod {kind} package predates local checkout edits'
    return None


def native_extension_problem(root=ROOT, native=None):
    """Explain why the local native extension is missing or built from stale source."""
    root = Path(root)
    native = Path(native) if native is not None else root / 'fujimod/bindings/python/python/fujimod/_native.abi3.so'
    if stale := active_package_problem(root, 'python'):
        return stale
    if not native.is_file():
        return f'The FujiMod native extension is not built; run `{REBUILD}`'

    from tools.workspace.checkout_setup import EXTENSION_SOURCE, native_input_fingerprint

    stamp = root / EXTENSION_SOURCE
    try:
        recorded = stamp.read_text().strip()
    except FileNotFoundError:
        return f'The FujiMod native extension source stamp is missing; run `{REBUILD}`'
    try:
        current = native_input_fingerprint(root)
    except (OSError, subprocess.CalledProcessError):
        return 'Cannot verify the FujiMod native extension source; initialize the FujiMod checkout and rebuild it'
    if recorded != current:
        return (f'The FujiMod native extension input fingerprint is {recorded}, but the current '
                f'build inputs require {current}; run `{REBUILD}`')
    return None


def problems(firmware_ids=()):
    found = []
    if Path(sys.prefix).resolve() != (ROOT/'.venv').resolve():
        found.append(f'{sys.executable} is not this checkout\'s environment (mise does not activate '
                     '.venv); run through `uv run` or .venv/bin/python')
    from tools.workspace import own_environment
    if borrowed := own_environment.problem(ROOT):
        found.append(borrowed)
    import importlib.util
    spec = importlib.util.find_spec('fujimod')
    active = ROOT / '.tools/fujimod-packages/python/active/fujimod'
    expected = {NATIVE.parent.resolve()}
    if active.is_dir():
        expected.add(active.resolve())
        if NATIVE.resolve() != (active / NATIVE.name).resolve():
            found.append(f'The checkout native extension differs from its active wheel; run `{REBUILD}`')
    if spec and spec.origin and Path(spec.origin).resolve().parent not in expected:
        found.append(f'fujimod imports from {Path(spec.origin).parent}, not this checkout; another '
                     'checkout ran `uv sync` in this environment. Run `uv sync` here')
    if problem := native_extension_problem(ROOT, NATIVE):
        found.append(problem)
    # Builds that read a boot ROM fetch and check it through firmware_registry.boot_rom_path.
    for path in update_file_paths(firmware_ids):
        if not (ROOT/path).is_file():
            continue  # Its first reader fetches or downloads it.
        with (ROOT/path).open('rb') as stream:
            if stream.read(len(LFS_POINTER)) == LFS_POINTER:
                found.append(f'{path} is an unfetched Git LFS pointer; run `git lfs pull --include={path}`')
    return found


def require(firmware_ids=()):
    if found := problems(firmware_ids):
        raise SystemExit('Preflight refused:\n  '+'\n  '.join(found))
