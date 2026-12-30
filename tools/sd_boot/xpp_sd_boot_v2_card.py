"""Compose and check the XPP SD boot v2 SD card of one release mod build.

The SD card holds the fixed loader (`ffboot.bin`, `ffsys.bin`), which never
depends on the selected mods, and `FMPATCH.BIN`, the boot patch built from the
same linked image the bundle exports. `manifest.json` ties all three to the
firmware, the loader's construction manifest and the mod build.
"""
import hashlib
import json
import struct
from pathlib import Path

from tools import firmware_registry as registry, stock_facts
from tools.boot_patch import format as fmt
from tools.boot_patch.xpp import load_facts

SCHEMA = 'xpp-sd-boot-v2-card-v1'
FILES = ('ffboot.bin', 'ffsys.bin', 'FMPATCH.BIN')
INSTALLERS = frozenset(('sd-autostart', 'sd-boot-v2-stage1-internal-flash-install', 'boot-setup'))


def digest(data):
    return hashlib.sha256(data).hexdigest()


def support(firmware_id):
    """None when this firmware has checked SD boot v2 facts, otherwise the refusal."""
    entry = registry.load(firmware_id)
    if entry.get('generation', {}).get('processor') != 'X-Processor Pro':
        return f'{firmware_id}: XPP SD boot v2 is built for X-Processor Pro bodies only'
    required = ('sd-boot-v2.json', 'segment-loader.json', 'flash-loader.json', 'update-load-map.json')
    missing = [name for name in required if not stock_facts.firmware_file(entry, name).is_file()]
    if missing:
        return f'{firmware_id}: no XPP SD boot v2 facts ({", ".join(missing)})'
    return None


def _manual_mods(path):
    manifest = json.loads(Path(path).read_bytes())
    # The linked image lists source records. A selection lists plain names.
    names = {row if isinstance(row, str) else row['name'] for row in manifest['mods']}
    names.update(row['name'] for row in manifest.get('availability', ()) if row['available'])
    if (INSTALLERS.intersection(names)
            or any(name.startswith('xpp_autostart_') for name in manifest.get('symbols', {}))):
        raise ValueError('Manual XPP SD boot must not include the autostart installer')
    return manifest


def _verify_runs(patch, manifest, directory, entry, facts):
    """Match the decoded writes to the linked image, even if a stale patch was rehashed."""
    from tools.boot_patch import xpp
    from tools.sd_boot import mods, xpp_segment_loader as segments

    if (manifest.get('target') != entry['id'] or manifest.get('mode') != 'image'
            or manifest.get('firmware_sha256') != entry['source']['sha256']
            or patch.checks or patch.boot_files or patch.boot_files_address):
        raise ValueError('Unexpected mod image or auxiliary boot data on the manual SD card')
    immediate = []
    for region in manifest.get('regions', ()):
        if region.get('initialization') == 'uninitialized':
            continue
        address = mods.number(region['address'])
        size = mods.number(region['size'])
        if not mods.fits_window(address, address + size, facts['immediate_ranges']):
            raise ValueError('Manual mod image lies outside the loader ranges')
        data = mods.read_file(directory, region)
        if len(data) != size:
            raise ValueError('Manual mod image has the wrong size')
        immediate.extend(xpp._immediate_runs(address, data))
    if tuple(immediate) != patch.immediate:
        raise ValueError('FMPATCH.BIN RAM writes differ from the mod image')

    segment = json.loads(stock_facts.firmware_file(entry, 'segment-loader.json').read_bytes())
    document = json.loads(stock_facts.firmware_file(entry, 'update-load-map.json').read_bytes())
    mapping = segments.segment_map(document, segment)
    spans = segments.ranges(mapping, segment['early_units'])
    groups = [[], [], []]
    for word in manifest.get('words', ()):
        address, old, new = (mods.number(word[k]) for k in ('address', 'old', 'new'))
        units = [unit for start, end, unit in spans if start <= address and address + 4 <= end]
        if address & 3 or len(units) != 1:
            raise ValueError('Manual mod word lies outside a unique initialized unit')
        phase = {6: 1, 7: 2}.get(units[0], 0)
        groups[phase].append(fmt.Run(address, struct.pack('<I', old), struct.pack('<I', new), True))
    if any(tuple(sorted(expected, key=lambda run: run.address)) != group.runs
           for expected, group in zip(groups, patch.groups, strict=True)):
        raise ValueError('FMPATCH.BIN hook words or installation phases differ from the mod image')


def compose_card(firmware_id, mod_directory, output):
    """Write the SD card of one image-mode mod build and return its manifest."""
    from toolchains import arm_gnu
    from tools.boot_patch.build import build_boot_patch
    from tools.sd_boot import xpp_sd_boot_v2_loader as loader, xpp_sd_boot_v2_patch as patch

    refusal = support(firmware_id)
    if refusal:
        raise ValueError(refusal)
    mod_directory = Path(mod_directory)
    _manual_mods(mod_directory / 'manifest.json')
    output = Path(output)
    toolchain = arm_gnu.bin_directory(registry.ROOT)
    if toolchain is None:
        raise ValueError('The pinned ARM GNU toolchain is not installed')
    files, loader_manifest = loader.build(firmware_id, toolchain=toolchain,
                                          release_store=False, autostart=False)
    facts = load_facts(firmware_id)
    entry = registry.load(firmware_id)
    data = build_boot_patch(facts, registry.source_path(entry), mod_directory)
    capacity = facts['patch_file']['capacity']
    if len(data) > capacity:
        raise ValueError(f'FMPATCH.BIN is {len(data):,} bytes; the loader reads at most {capacity:,}')
    files = dict(files, **{'FMPATCH.BIN': data})
    manifest = dict(schema=SCHEMA, firmware_id=firmware_id, firmware_sha256=entry['source']['sha256'],
                    files={name: dict(bytes=len(files[name]), sha256=digest(files[name])) for name in FILES},
                    loader=loader_manifest, patch=patch.receipt(data, facts, mod_directory),
                    mods_manifest_sha256=digest((mod_directory / 'manifest.json').read_bytes()))
    output.mkdir(parents=True, exist_ok=False)
    for name in FILES:
        (output / name).write_bytes(files[name])
    (output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    return manifest


def verify_card(directory, firmware_id, mods_manifest):
    """Check an SD card against its manifest, this firmware and the bundle's mod build."""
    directory = Path(directory)
    refusal = support(firmware_id)
    if refusal:
        raise ValueError(refusal)
    if ({path.name for path in directory.iterdir()} != {*FILES, 'manifest.json'}
            or any(path.is_symlink() or not path.is_file() for path in directory.iterdir())):
        raise ValueError('Unexpected files on the manual XPP SD card')
    manifest = json.loads((directory / 'manifest.json').read_text())
    entry = registry.load(firmware_id)
    loader = manifest.get('loader', {})
    source = entry['source']['sha256']
    facts = load_facts(firmware_id)
    if (manifest.get('schema') != SCHEMA or manifest.get('firmware_id') != firmware_id
            or manifest.get('firmware_sha256') != source
            or loader.get('firmware_id') != firmware_id or loader.get('source_sha256') != source
            or loader.get('kind') != 'xpp-fixed-sd-boot-v2-loader'
            or loader.get('resident_space') != facts['resident_space']
            or loader.get('staging') != facts['staging']
            or 'release_store' in loader or loader.get('experimental_fast_sd')
            or set(loader.get('files', {})) != {'ffboot.bin', 'ffsys.bin'}):
        raise ValueError('FujiMod XPP SD boot v2 SD card differs from its bundle')
    if set(manifest.get('files', {})) != set(FILES):
        raise ValueError('FujiMod XPP SD boot v2 SD card file list is wrong')
    for name in FILES:
        row = manifest['files'][name]
        data = (directory / name).read_bytes()
        if not data or len(data) != row.get('bytes') or digest(data) != row.get('sha256'):
            raise ValueError('FujiMod boot file differs from its SD card manifest: ' + name)
        if name == 'FMPATCH.BIN':
            patch_data = data
        elif loader['files'][name] != dict(size=len(data), sha256=row['sha256']):
            raise ValueError('FujiMod fixed loader differs from its construction manifest: ' + name)
    mods = _manual_mods(mods_manifest)
    receipt = manifest['patch']
    mods_hash = digest(Path(mods_manifest).read_bytes())
    if (manifest.get('mods_manifest_sha256') != mods_hash or receipt.get('manifest_sha256') != mods_hash
            or receipt.get('mods') != mods['mods']):
        raise ValueError('FujiMod XPP SD boot v2 patch does not identify this mod build')
    if (receipt.get('patch_sha256') != digest(patch_data) or receipt.get('patch_bytes') != len(patch_data)
            or receipt.get('firmware_id') != firmware_id or receipt.get('source_sha256') != source
            or receipt.get('facts_sha256') != digest(json.dumps(facts, sort_keys=True).encode())
            or len(patch_data) > facts['patch_file']['capacity']):
        raise ValueError('FMPATCH.BIN differs from its receipt or exceeds loader capacity')
    patch = fmt.decode(patch_data)
    resident_size, = struct.unpack_from('<I', patch_data, fmt.HEADER_FIELDS['resident_size'])
    if (patch.firmware_id != registry.release_identity(firmware_id)
            or patch.resident_address != facts['resident_space']['address']
            or resident_size > facts['resident_space']['size']
            or [g.trigger_site for g in patch.groups] != [t['address'] for t in facts['triggers']]):
        raise ValueError('FMPATCH.BIN does not match the target firmware and loader')
    _verify_runs(patch, mods, Path(mods_manifest).parent, entry, facts)
    return manifest
