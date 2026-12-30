"""First-install SD boot v2 ZIP for both X-E3 1.32 stock startup variants."""
import json
from pathlib import Path
import tempfile
import zipfile

from toolchains import arm_gnu
from tools import firmware_registry, sd_boot_v2_release as release
from tools.release import version
from tools.sd_boot import xpp_sd_boot_v2_loader as loader

FIRMWARE = 'xe3-132'
SELECTORS = (1, 2)


def package(images, directory, boot, capacity, records, archive, release_version):
    selectors = [row['device_selector'] for row in records if row['firmware_id'] == FIRMWARE]
    if sorted(selectors) != list(SELECTORS) or set(images) != set(SELECTORS):
        raise ValueError('Expected X-E3 loader records and images for selectors 1 and 2')
    manifest = dict(firmware=FIRMWARE.upper(), version=release_version, fs={})
    for selector in SELECTORS:
        image = images[selector]
        patch = release.build_firmware_patch(
            FIRMWARE, image, shared_selector=selector, output=directory / f'd{selector}.patch')
        size = patch.stat().st_size
        if not 0 < size <= capacity:
            raise ValueError(f'X-E3 selector {selector} patch does not fit the shared loader')
        digest = release.sha256_file(patch)
        patch.replace(directory / release.store_name(digest))
        manifest['fs'][f'/firmware-d{selector}.patch'] = dict(size=size, sha256=digest)

    card = directory / 'card'
    release.write_card_tree(card, boot, manifest, directory)
    release.check_card_tree(card, boot, manifest)
    with zipfile.ZipFile(archive, 'x', zipfile.ZIP_DEFLATED) as output:
        for path in sorted(card.rglob('*')):
            if path.is_file():
                # Keep local build timestamps out of the archive.
                item = zipfile.ZipInfo(path.relative_to(card).as_posix())
                output.writestr(item, path.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)


def build_images(build):
    images = {}
    first = None
    for selector in SELECTORS:
        bundle = build(FIRMWARE, device_selector=selector)
        source = json.loads((bundle / 'sources.json').read_text())
        # The startup image differs by design. The source bytes, revisions
        # stamped into the image and the build day must agree.
        identity = tuple(source[key] for key in (
            'fingerprint', 'git_head', 'fujimod_head', 'dirty', 'build_date', 'toolchain'))
        if first is not None and identity != first:
            raise ValueError('X-E3 build inputs changed between selectors. Rebuild both from one checkout.')
        first = identity
        images[selector] = bundle / 'mods'
    return images


def build_card(build):
    root = firmware_registry.ROOT
    toolchain = arm_gnu.bin_directory(root)
    if toolchain is None:
        raise ValueError('Install Arm GNU 13.2.Rel1 with decomp/toolchain/arm-gnu-13/setup.py')
    output = root / 'out/firmware' / FIRMWARE
    output.mkdir(parents=True, exist_ok=True)
    destination = output / 'FujiMod-XE3-132.zip'
    with tempfile.TemporaryDirectory(dir=output) as tmp:
        directory = Path(tmp)
        files, metadata = loader.build(
            FIRMWARE, toolchain=toolchain, shared=True, release_store=True, root=directory / 'build')
        for name, data in files.items():
            (directory / name).write_bytes(data)
        release.write_json(directory / 'manifest.json', metadata)
        boot, capacity = release.xpp_boot_files(firmware_registry.load(FIRMWARE), directory)
        images = build_images(build)
        archive = directory / destination.name
        package(images, directory, boot, capacity, metadata['shared']['records'], archive, version.current())
        archive.replace(destination)
    return destination
