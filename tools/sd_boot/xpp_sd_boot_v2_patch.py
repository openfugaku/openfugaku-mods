"""Build an offline XPP FMPATCH.BIN and provenance receipt from selected mods."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess

from decomp.tools.mod_sd_card_a7 import card_data_region, card_region, number
from tools import firmware_registry as registry
from tools.boot_patch import format as fmt
from tools.boot_patch.build import BuildError, build_boot_patch
from tools.boot_patch.xpp import load_facts
from tools.sd_boot import xpp_availability, xpp_mods


def release_data_reserve(target, mod_count, *, thumb, arm_size_policy, region=None, mods=()):
    """Return (data region, minimum data free, code region, minimum code free) for this build
    profile, or None. A selection with the policy's split mod (the OTA updater's extension
    image) keeps the larger split reserves."""
    policy = target.get('release_data_reserve')
    if 'release_data_reserve' not in target:
        return None
    fields = ('minimum_mods', 'minimum_free_bytes')
    split_fields = ('split_minimum_free_bytes', 'split_minimum_code_free_bytes')
    if not isinstance(policy, dict) or any(
        type(policy.get(field)) is not int or policy[field] <= 0
        for field in (*fields, *(split_fields if 'split_mod' in policy else ()))
    ) or ('split_mod' in policy and not isinstance(policy['split_mod'], str)):
        raise BuildError('release_data_reserve requires positive integer minimum_mods and minimum_free_bytes'
                         ' (and split reserves with split_mod)')
    if not (thumb and arm_size_policy) or mod_count < policy['minimum_mods']:
        return None
    code = card_region(target, region)
    data = card_data_region(target, code)
    split = policy.get('split_mod') in mods
    minimum_data_free = policy['split_minimum_free_bytes'] if split else policy['minimum_free_bytes']
    minimum_code_free = policy['split_minimum_code_free_bytes'] if split else 0
    if data is None or minimum_data_free > number(data['size']):
        raise BuildError('release_data_reserve requires a paired data region large enough for the reserve')
    return data['name'], minimum_data_free, code['name'], minimum_code_free


def region_headroom(target, regions, reserve=None, *, model=''):
    capacities = {
        row['name']: (number(row.get('address', 0)), number(row['size']))
        for row in target['card_regions']
    }
    result = []
    for region in regions:
        start, size = capacities[region['name']]
        linked_start = number(region.get('address', start))
        capacity = start + size - linked_start
        result.append(dict(region, capacity=capacity, free_bytes=capacity - region['size']))
    if reserve:
        region_name, minimum_data_free, code_name, minimum_code_free = reserve
        for name, minimum, kind in ((region_name, minimum_data_free, 'data'),
                                    (code_name, minimum_code_free, 'code')):
            if not minimum:
                continue
            row = next((region for region in result if region['name'] == name), None)
            if row is None:
                raise BuildError(f'The large SD card build omitted {kind} region {name}')
            if row['free_bytes'] < minimum:
                label = ' '.join(filter(None, (model, name)))
                raise BuildError(f"{label} has {row['free_bytes']:,} bytes free. "
                                 f"The large SD card build requires at least {minimum:,} bytes free.")
    return result


def receipt(data, facts, directory):
    decoded = fmt.decode(data)
    manifest_path = Path(directory) / 'manifest.json'
    manifest = json.loads(manifest_path.read_text())
    root = registry.ROOT
    resident = root / 'decomp/mods/lib/patching'
    sources = {str(path.relative_to(root)): hashlib.sha256(path.read_bytes()).hexdigest()
               for path in (Path(__file__), root / 'tools/boot_patch/build.py',
                            root / 'tools/boot_patch/xpp.py', root / 'tools/boot_patch/xpp_resident.py',
                            root / 'tools/boot_patch/format.py',
                            resident / 'camera/resident.c', resident.parent / 'caches/xpp/boot/cache_armv7a.c',
                            resident / 'include/fm_boot_patch.h',
                            resident / 'include/fm_boot_patch_resident.h',
                            resident.parent / 'boot-patch-format/include/fm_boot_patch_format.h',
                            resident.parent / 'caches/include/fm_boot_patch_cache.h',
                            root / 'decomp/mods/lib/word-access/word_access.c',
                            root / 'decomp/mods/lib/restart/xpp/park.c')}
    from tools.sd_boot import xpp_flash_loader as flash
    from toolchains import arm_gnu
    compiler_files = arm_gnu.verified_files(arm_gnu.bin_directory(root),
                                           flash.load(facts['firmware_id'])['compiler']['files'])
    return dict(firmware_id=facts['firmware_id'], mods=manifest['mods'],
        source_sha256=facts['source_sha256'],
        facts_sha256=hashlib.sha256(json.dumps(facts, sort_keys=True).encode()).hexdigest(),
        manifest_sha256=hashlib.sha256(manifest_path.read_bytes()).hexdigest(),
        source_hashes=sources, compiler=manifest.get('toolchain'), compiler_files=compiler_files,
        flags=manifest.get('flags'),
        regions=manifest.get('regions'),
        immediate_runs=len(decoded.immediate),
        immediate_bytes=sum(len(run.new) for run in decoded.immediate),
        total_runs=len(decoded.immediate) + sum(len(group.runs) for group in decoded.groups),
        groups=[dict(trigger=trigger['name'], runs=len(group.runs),
                     bytes=sum(len(run.new) for run in group.runs))
                for trigger, group in zip(facts['triggers'], decoded.groups)],
        resident_address=decoded.resident_address,
        resident_size=struct.unpack_from('<I', data, fmt.HEADER_FIELDS['resident_size'])[0],
        patch_bytes=len(data), patch_sha256=hashlib.sha256(data).hexdigest(),
        cross_check='host full-image mod regions and every word match')


def require_complete_selection(directory):
    """An explicit patch selection must never inherit image-mode partial builds."""
    manifest = json.loads((Path(directory) / 'manifest.json').read_text())
    if 'xpp_autostart_restore' in manifest.get('symbols', {}):
        raise BuildError('The stock boot restore command requires a full resident image')
    refused = [row for row in manifest['availability'] if not row['available']]
    if refused:
        detail = '; '.join(f"{row['name']}: " +
                           '; '.join(reason['message'] for reason in row['reasons'])
                           for row in refused)
        raise BuildError('selected mods unavailable: ' + detail)
    return manifest


def record_links(entry, selection, directories, source, manifest, build_receipt):
    """Publish only the explicit mods that linked and passed the full-image gate."""
    from decomp.tools import mod_ninja_xpp, mod_sd_card_a7
    from tools.bringup import progress

    firmware_id = entry['id']
    _, _, loader = mod_sd_card_a7.toolchain_modules()
    body = mod_sd_card_a7.body_for_target(firmware_id)
    owners = {mod_ninja_xpp.mod_unit(directory, loader, body, runtime=False,
                                    target_name=firmware_id).owner for directory in directories}
    linked = {row['name'] for row in manifest['mods']}
    if len(owners) != len(selection) or not owners.issubset(linked):
        raise BuildError('linked manifest differs from the requested XPP selection')
    if (progress.link_input_digest(progress.link_inputs(entry, source['image_mode']))
            != progress.link_input_digest(source['files'])):
        raise BuildError('XPP link inputs changed while building')
    proof = {key: build_receipt[key] for key in ('patch_bytes', 'patch_sha256', 'manifest_sha256')}
    proof['linked'] = sorted(linked)
    progress.record_mod_build(entry, set(selection) & set(progress.shipped()), source, patch=proof)
    progress.record(entry, 'mod-target', 'pass', source=(
        'XPP patch builder checked the registered firmware, target regions and stock words '
        f"against the full image. Patch SHA-256 {proof['patch_sha256']}."))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firmware_id')
    parser.add_argument('--mods', nargs='+', required=True, metavar='NAME')
    parser.add_argument('--thumb', action=argparse.BooleanOptionalAction, default=False)
    parser.add_argument('--arm-size-policy', action=argparse.BooleanOptionalAction, default=False,
                        help='optimize ARM C for size on a qualified target, retaining manifest hot paths')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--record-progress', action='store_true',
                        help='record shipped link outcomes after the full-image comparison passes')
    args = parser.parse_args(argv)
    facts = load_facts(args.firmware_id)
    output = args.output.resolve()
    if not output.is_relative_to(registry.ROOT):
        parser.error('output must be an ignored directory inside the worktree')
    if subprocess.run(['git', 'check-ignore', '--quiet', str(output / 'receipt.json')],
                      cwd=registry.ROOT, timeout=30).returncode:
        parser.error('output must be ignored by Git')
    if output.exists():
        parser.error('output must be fresh')
    directories = [xpp_availability.build_directory(name, args.firmware_id) for name in args.mods]
    target = xpp_mods.load_target(args.firmware_id)
    entry = registry.load(args.firmware_id)
    try:
        region = card_region(target, None)['name']
        reserve = release_data_reserve(target, len(set(directories)), mods=args.mods, thumb=args.thumb,
                                       arm_size_policy=args.arm_size_policy, region=region)
    except ValueError as error:
        parser.exit(1, f'{error}\n')
    source = None
    if args.record_progress:
        from tools.bringup import graph, progress

        if (graph.processor(entry) not in graph.XPP
                or not json.loads((registry.ROOT / progress.target_file(entry)).read_text()).get('card_regions')):
            parser.error('progress requires a checked XPP target with qualified SD card regions')
        mode = progress.XPP_PATCH_LINK_MODE
        source = dict(selection=args.mods, thumb=args.thumb, arm_size_policy=args.arm_size_policy,
                      image_mode=mode, files=progress.link_inputs(entry, mode))
    output.mkdir(parents=True)
    build = output / 'mod-image'
    try:
        xpp_mods.request_build(args.firmware_id, directories, build, thumb=args.thumb,
                               arm_size_policy=args.arm_size_policy, region=region)
    except ValueError as error:
        if reserve and 'mod data region overflow' in str(error):
            region_name, minimum_data_free = reserve[:2]
            parser.exit(1, f'{entry["model"]} {region_name} overflowed. The large SD card build requires '
                        f'at least {minimum_data_free:,} bytes free.\n')
        parser.exit(1, f'{error}\n')
    try:
        manifest = require_complete_selection(build)
        regions = region_headroom(target, manifest['regions'], reserve, model=entry['model'])
    except BuildError as error:
        parser.exit(1, f'{error}\n')
    data = build_boot_patch(facts, registry.source_path(entry), build)
    record = receipt(data, facts, build)
    record['regions'] = regions
    if args.arm_size_policy:
        record['arm_size_policy'] = True
    (output / 'FMPATCH.BIN').write_bytes(data)
    (output / 'receipt.json').write_text(json.dumps(record, indent=2) + '\n')
    if source is not None:
        record_links(entry, args.mods, directories, source, manifest, record)
    print(json.dumps(record, indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
