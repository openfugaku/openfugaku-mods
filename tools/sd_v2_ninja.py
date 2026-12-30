"""Package a selected FujiMod image as one SD boot v2 Ninja edge."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shlex
import shutil
import tarfile

from decomp.tools import build_scratch, ninja_graph, workspace_readers
from tools import firmware_registry, sd_boot_v2_release, sd_v2_build
from tools.release import version as release_version
from tools.workspace.file_clone import clone_file

ROOT = Path(__file__).resolve().parents[1]
# One directory per package. The disk cleaner gives them their own limit.
WORKSPACE = 'sd-v2-package'
SETTINGS_MEMBERS = ('actions.c', 'actions.generated.h', 'bindings.c', 'bindings.generated.h')
PACKAGE_MEMBERS = ('release', 'sd-card', 'startup', 'sd-card.json',
                   sd_v2_build.STAGE2_LAYOUT.name, sd_v2_build.STAGE3_LAYOUT.name)


def selected_settings(image: Path) -> Path | None:
    """Locate the settings compiled into this image using its checked input receipt."""
    receipt = image / 'source-inputs.json'
    if not receipt.is_file():
        return None
    manifest = json.loads((image / 'manifest.json').read_text())
    expected = next((item.get('assets', {}).get('outputs', {}) for item in manifest['libs']
                     if item['name'] == 'settings'), {})
    generated = json.loads(receipt.read_text())['generated']
    directories = dict.fromkeys(Path(path).parent for path in generated
                               if Path(path).name in SETTINGS_MEMBERS)
    for directory in directories:
        # The receipt can come from another process's build.
        workspace_readers.hold_containing(directory)
        if all((path := directory / name).is_file() and
               hashlib.sha256(path.read_bytes()).hexdigest() == expected.get(name)
               for name in SETTINGS_MEMBERS):
            return directory
    return None


def package(firmware: str, output: Path, image: Path, *, version: str | None = None,
            source_fingerprint: str, environment) -> None:
    """Build the release files from the image and the settings already selected for it."""
    settings = selected_settings(image)
    if settings is None:
        settings = sd_v2_build.settings_codecs_for_image(firmware, image)
    version = version or release_version.current()
    sd_boot_v2_release.validate_version(version)
    notes = ROOT / 'release-notes' / f'{version}.md'
    note_inputs = (notes,) if notes.is_file() else ()
    # Tools and pinned inputs are built here, where a failure can still stop
    # the build; the packaging action only reads them. They live under the
    # checkout's out tree and .tools caches, which no action may write.
    tools = sd_v2_build.prepare_tools(settings)
    stock_dat = firmware_registry.source_path(firmware_registry.load(firmware))
    patch = sd_boot_v2_release.build_firmware_patch(firmware, image, official_dat=stock_dat)
    manifest = sd_boot_v2_release.manifest_tool()
    pins = sd_boot_v2_release.load_pinned_inputs()
    metadata_inputs = set()
    sd_boot_v2_release.declared_release_files(image, pins, metadata_inputs=metadata_inputs)
    identity = json.dumps([firmware, str(image), version, environment['FUJIMOD_COMMIT'],
                           source_fingerprint, bool(note_inputs), str(tools.stage2), str(tools.stage3), str(tools.sd_card),
                           str(patch), str(manifest)])
    # Keep the registrations and publications for this build root under one
    # Ninja workspace lease. A root inside the checkout is written relative to
    # it, like the mod graphs.
    scratch = build_scratch.build_root()
    workspace = ninja_graph.NinjaWorkspace(scratch / 'ninja' / WORKSPACE,
                                           build_root=scratch, working=ROOT,
                                           # The package is unpacked before the lock is released.
                                           read_after_build=False)
    key = hashlib.sha256(ninja_graph.relocated_text(identity, workspace.context_root)
                         .encode()).hexdigest()[:24]
    # The action owns this directory: it stages the package tar inside it, so
    # every file it writes is one of its declared outputs.
    payload = workspace.directory / key / 'package'
    with workspace.locked() as run:
        # A bundle renames its export tree to `mods/` once packaging finishes,
        # so the action reads a private copy the driver keeps current.
        copied = workspace.directory / key / 'image'
        shutil.rmtree(copied, ignore_errors=True)
        shutil.copytree(image, copied, copy_function=clone_file)
        command = [ninja_graph.relocated_path(path) if isinstance(path, Path) else path
                   for path in (ninja_graph.PYTHON, '-m', __name__, firmware, payload, copied,
                                settings, version, '--stage2', tools.stage2, '--stage3', tools.stage3, '--stage3-layout',
                                tools.layout, '--sd-card', tools.sd_card, '--patch', patch,
                                '--manifest', manifest, '--stock-dat', stock_dat)]
        graph = ninja_graph.Graph(ROOT)
        graph.rule('sd_v2_package', ninja_graph.escape(shlex.join(map(str, command))), audit=True,
                   runner=True)
        graph.edge([payload], 'sd_v2_package',
                   [*sorted(copied.iterdir()), *(settings / name for name in SETTINGS_MEMBERS),
                    *note_inputs],
                   implicit=[Path(__file__), Path(sd_v2_build.__file__), Path(sd_boot_v2_release.__file__),
                             tools.stage3, tools.layout, tools.sd_card, patch, manifest, stock_dat,
                             tools.stage2, tools.stage2.with_suffix('.json'), sd_boot_v2_release.INPUTS_PATH,
                             *(pin.path for pin in pins.values()), *sorted(metadata_inputs)])
        run.register(f'{WORKSPACE}-{key}', graph)
        run.build(payload, env=environment)
        with tarfile.open(payload / 'package.tar', 'r:') as archive:
            archive.extractall(output, filter='data')


def assemble(firmware: str, output: Path, image: Path, settings: Path, version: str, *,
             tools: sd_v2_build.PreparedTools, patch: Path, manifest: Path, stock_dat: Path) -> None:
    """Publish a complete package for Ninja after SD assembly has verified it."""
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    stage = output / 'stage'
    shutil.rmtree(stage, ignore_errors=True)
    try:
        stage.mkdir()
        sd_v2_build.build(firmware, stage, image, version, settings_generated=settings,
                          tools=tools, patch=patch, manifest=manifest, stock_dat=stock_dat)
        pending = stage / 'package.tar'
        with tarfile.open(pending, 'w:') as archive:
            for name in PACKAGE_MEMBERS:
                archive.add(stage / name, arcname=name)
        pending.replace(output / 'package.tar')
    finally:
        shutil.rmtree(stage, ignore_errors=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firmware')
    parser.add_argument('payload', type=Path)
    parser.add_argument('image', type=Path)
    parser.add_argument('settings', type=Path)
    parser.add_argument('version')
    parser.add_argument('--stage2', type=Path, required=True)
    parser.add_argument('--stage3', type=Path, required=True)
    parser.add_argument('--stage3-layout', type=Path, required=True)
    parser.add_argument('--sd-card', type=Path, required=True)
    parser.add_argument('--patch', type=Path, required=True)
    parser.add_argument('--manifest', type=Path, required=True)
    parser.add_argument('--stock-dat', type=Path, required=True)
    args = parser.parse_args()
    tools = sd_v2_build.PreparedTools(args.stage2, args.stage3, args.stage3_layout, args.sd_card)
    assemble(args.firmware, args.payload, args.image, args.settings, args.version,
             tools=tools, patch=args.patch, manifest=args.manifest, stock_dat=args.stock_dat)


if __name__ == '__main__':
    main()
