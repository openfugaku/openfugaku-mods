"""Assemble a first-install SD boot v2 tree within a captured build source.

``--automatic-start DIRECTORY`` adds only the automatic-start files to an existing SD card
directory, the loader-mods SD card of an X30 FujiMod build."""
import hashlib
import json
import os
from dataclasses import dataclass
from pathlib import Path
import shlex
import shutil
import subprocess
import sys

from tools import firmware_registry, sd_boot_v2_release
from tools.release import version as release_version

ROOT = Path(__file__).resolve().parents[1]


@dataclass(frozen=True)
class SettingsCodecsRequest:
    """A canonical settings codec bundle that tests declare as a build target."""


SETTINGS_CODECS_ENV = "X70_SETTINGS_CODECS_DIR"
STAGE2_IMAGE = ROOT / 'out/firmware/exr-processor/sd-boot-v2-stage2/sd-boot-v2-stage2.generated.bin'
STAGE2_LAYOUT = STAGE2_IMAGE.with_suffix('.json')
STAGE3_IMAGE = ROOT / 'out/firmware/exr-processor/sd-boot-v2-stage3/sd-boot-v2-stage3.generated.bin'
STAGE3_LAYOUT = STAGE3_IMAGE.with_suffix('.json')


@dataclass(frozen=True)
class PreparedTools:
    """The loaders an SD boot v2 tree is assembled from.

    A packaging action may only read them, so they are built before its edge
    runs. Both loaders write their images under the checkout's out tree,
    which no action may touch."""

    stage2: Path
    stage3: Path
    layout: Path
    sd_card: Path


def prepare_stage2():
    """One universal loader for every EXR II body, linked with the canonical settings codecs.

    It never takes a body's own codecs: every body publishes the same FM_EXR2.BIN.
    Ninja tracks C headers through the builder's depfile."""
    from decomp.tools import build_toolchain, ninja_graph

    settings_generated = settings_codecs()

    loader = ROOT / 'tools/sd-card-loaders'
    catalog = ROOT / 'fujimod/catalog'
    inputs = [loader / 'Cargo.toml', loader / 'Cargo.lock', *sorted((loader / 'src').glob('*.rs')),
              catalog / 'exr2-boot-identity.generated.json', *sorted((catalog / 'boot-roms').glob('*.json')),
              ROOT / '.tools/arm-runtime/13.2.rel1/libgcc.a']
    for document in sorted((catalog / 'firmware').glob('*/*/sd-boot-v2-autostart.generated.json')):
        inputs.extend((document, document.with_name('firmware.json'),
                       catalog / 'bodies' / document.parents[1].name / 'body.json'))
    toolchain = build_toolchain.native_root(ROOT)
    inputs.extend(toolchain / path for path in ('gcc-4.6.4/bin/arm-linux-gnueabi-gcc',
                  'binutils/bin/arm-linux-gnueabi-ld', 'binutils/bin/arm-linux-gnueabi-objcopy'))
    inputs.extend(settings_generated / name for name in
                  ('actions.c', 'bindings.c', 'actions.generated.h', 'bindings.generated.h'))
    workspace = ninja_graph.NinjaWorkspace(ROOT / 'out/ninja/sd-v2-stage2')
    with workspace.locked() as run:
        for path in (STAGE2_IMAGE, STAGE2_LAYOUT, STAGE2_IMAGE.with_suffix('.bin.d')):
            if path.is_symlink():
                path.unlink()
        graph = ninja_graph.Graph(ROOT)
        command = ['env', f'X70_SETTINGS_GENERATED_DIR={settings_generated.resolve()}', 'cargo', 'run',
                   '--quiet', '--manifest-path', str(loader / 'Cargo.toml'), '--', 'sd-boot-v2-stage2']
        graph.rule('sd_v2_stage2', ninja_graph.escape(shlex.join(command)),
                   depfile=str(STAGE2_IMAGE) + '.d', audit=True)
        graph.edge([STAGE2_IMAGE], 'sd_v2_stage2', inputs, implicit_outputs=[STAGE2_LAYOUT])
        run.register('sd-v2-stage2', graph)
        run.build(STAGE2_IMAGE, STAGE2_LAYOUT)
    return STAGE2_IMAGE


def prepare_stage3(settings_generated, *, quiet=False):
    """Build the stage 3 of an image's settings codecs; return its own copy of the image and layout.

    The loader's build has one output and one work directory per checkout, while
    builds of several cameras run side by side, each with its own settings. They
    take turns here, and each keeps a copy named by its contents, which no later
    build changes.
    """
    from decomp.tools.build_gc import directory_lock

    with directory_lock(STAGE3_IMAGE.parent, name='.stage3-lock'):
        # The dependency tree links non-source inputs; never overwrite its stage-3 output.
        for path in STAGE3_IMAGE.parent.glob('sd-boot-v2-stage3.generated.*'):
            if path.is_symlink():
                path.unlink()
        subprocess.run(['cargo', 'run', *(['--quiet'] if quiet else []),
                        '--manifest-path', str(ROOT / 'tools/sd-card-loaders/Cargo.toml'),
                        '--', 'sd-boot-v2-stage3'], check=True, env=settings_codec_environment(settings_generated),
                       **({'capture_output': True} if quiet else {}))
        contents = {path.name: path.read_bytes() for path in (STAGE3_IMAGE, STAGE3_LAYOUT)}
        key = hashlib.sha256(b''.join(hashlib.sha256(data).digest() for data in contents.values())).hexdigest()
        own = STAGE3_IMAGE.parent / 'images' / key[:24]
        own.mkdir(parents=True, exist_ok=True)
        for name, data in contents.items():
            path = own / name
            if not path.is_file() or path.read_bytes() != data:
                temporary = path.with_name(f'{name}.tmp')
                temporary.write_bytes(data)
                temporary.replace(path)
    return own / STAGE3_IMAGE.name, own / STAGE3_LAYOUT.name


def prepare_tools(settings_generated):
    """Build both release loaders and the SD card tool; stage 3 uses the image's settings codecs."""
    stage2 = prepare_stage2()
    stage3, layout = prepare_stage3(settings_generated)
    subprocess.run(['cargo', 'build', '--manifest-path', str(ROOT / 'fujimod/Cargo.toml'),
                    '-p', 'fujimod-recovery', '--bin', 'fujimod-sd-card'], check=True)
    return PreparedTools(stage2, stage3, layout, ROOT / 'fujimod/target/debug/fujimod-sd-card')


def settings_codecs():
    """Request the canonical settings codec bundle for the default target selection."""
    directory = os.environ.get(SETTINGS_CODECS_ENV)
    if directory and (Path(directory) / 'actions.generated.h').is_file():
        return Path(directory)
    from decomp.tools.mod_ninja import request_settings_codecs
    path = request_settings_codecs()
    os.environ[SETTINGS_CODECS_ENV] = str(path)
    return path


def settings_codec_environment(settings_generated):
    """Environment for a loader build that consumes the canonical codec bundle."""
    return dict(os.environ, X70_SETTINGS_GENERATED_DIR=str(Path(settings_generated).resolve()))


def settings_codecs_for_image(firmware, image):
    """Request the settings bundle for the target and mods in a built image."""
    image = Path(image)
    manifest = json.loads((image / 'manifest.json').read_text())
    target = manifest.get('target')
    mods = manifest.get('mods')
    if target != firmware or not isinstance(mods, list):
        raise ValueError(f'{image}: manifest does not describe the requested firmware image')
    specs = tuple(row['directory'] for row in mods
                  if isinstance(row, dict) and isinstance(row.get('directory'), str))
    if len(specs) != len(mods):
        raise ValueError(f'{image}: manifest has an invalid mod catalog')
    manifest_options = manifest.get('options', {})
    if (not isinstance(manifest_options, dict) or
            any(not isinstance(owner, str) or not owner or not isinstance(values, dict) or
                any(not isinstance(name, str) or type(value) is not int
                    for name, value in values.items())
                for owner, values in manifest_options.items())):
        raise ValueError(f'{image}: manifest has an invalid selection option map')
    # A profile sets options for mods the body leaves out; the codecs cover only built mods and libraries.
    built = {row.get('name') for row in mods}
    options = tuple((owner, tuple(sorted(values.items())))
                    for owner, values in sorted(manifest_options.items())
                    if owner in built or owner.startswith('lib-'))
    from decomp.tools.mod_ninja import AssetBundleRequest, request_settings_codecs
    return request_settings_codecs(AssetBundleRequest(specs, target=target, options=options))


def _empty_directory(path):
    """Whether `path` is absent or an empty directory, the only place the release writes its card tree."""
    return not path.exists() or path.is_dir() and not any(path.iterdir())


def automatic_start(firmware, output, image, card, version=None, *, settings_generated=None,
                    tools=None, patch=None, manifest=None, stock_dat=None):
    """Add the SD boot v2 automatic start of a mod image to `card` and return the startup directory.

    `card` takes FM_EXR2.BIN, the stage 2 that FUJIMOD > BOOT SETUP > AUTOMATIC starts, and the
    FUJIMOD/SYSTEM tree it reads; `output` takes the release and the startup files built on the
    way. FFBOOT.BIN and FFSYS.BIN are not copied here: on an SD card that already holds a
    loader-mods image they would replace its ffboot.bin and ffsys.bin, FAT being case-insensitive.
    """
    output, image, card = Path(output), Path(image), Path(card)
    settings_generated = Path(settings_generated) if settings_generated is not None else settings_codecs_for_image(firmware, image)
    if not settings_generated.is_dir():
        raise FileNotFoundError(f'settings codec bundle is unavailable: {settings_generated}')
    tools = tools or prepare_tools(settings_generated)
    version = version or release_version.current()
    # The release writes its tree only into an absent or an empty directory. An SD card that
    # already holds an image, the loader-mods SD card, takes a copy of the tree built beside it.
    staged = card if _empty_directory(card) else output / 'card'
    sd_boot_v2_release.build(firmware, version, output / 'release', staged, stage2_path=tools.stage2, stage3=tools.stage3,
                             mod_image=image, patch=patch, manifest_executable=manifest)
    # Keep emulator timing labels beside the bundle and bind them to its loaders.
    for binary, path in ((tools.stage2, tools.stage2.with_suffix('.json')), (tools.stage3, tools.layout)):
        layout = json.loads(path.read_text())
        layout['image_sha256'] = sd_boot_v2_release.sha256_file(binary)
        (output / path.name).write_text(json.dumps(layout, indent=2) + '\n')
    if staged != card:
        shutil.copytree(staged, card, dirs_exist_ok=True)
    startup = output / 'startup'
    if stock_dat is None:
        stock_dat = firmware_registry.source_path(firmware_registry.load(firmware))
    subprocess.run([str(tools.sd_card), 'sd-boot-v2-stage1', firmware, str(stock_dat), str(startup)], check=True)
    return startup


def build(firmware, output, image, version=None, *, settings_generated=None, tools=None,
          patch=None, manifest=None, stock_dat=None):
    """Assemble the first-install SD boot v2 tree: the automatic-start files, the stock-button
    startup files over them and sd-card.json."""
    output = Path(output)
    card = output / 'sd-card'
    if not _empty_directory(card):
        raise ValueError(f'card directory must be absent or empty: {card}')
    startup = automatic_start(firmware, output, image, card, version, settings_generated=settings_generated,
                              tools=tools, patch=patch, manifest=manifest, stock_dat=stock_dat)
    for source, destination in (('ffboot.bin', 'FFBOOT.BIN'),
                                ('ffsys.bin', 'FFSYS.BIN')):
        shutil.copyfile(startup / source, card / destination)
    files = {str(p.relative_to(card)): hashlib.sha256(p.read_bytes()).hexdigest()
             for p in sorted(card.rglob('*')) if p.is_file()}
    folder = firmware_registry.release_folder(firmware)
    (output / 'sd-card.json').write_text(json.dumps(
        {'files': files, 'remove': [f'FUJIMOD/SYSTEM/{folder}/B.JSN']}, indent=2) + '\n')


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firmware')
    parser.add_argument('output')
    parser.add_argument('image')
    parser.add_argument('--version', help='release version (defaults to the current date version)')
    parser.add_argument('--automatic-start', type=Path, metavar='DIRECTORY',
                        help='add only the automatic-start files to this SD card directory instead of '
                             'assembling a first-install SD boot v2 tree')
    args = parser.parse_args()
    if args.automatic_start is None:
        build(args.firmware, args.output, args.image, args.version)
    else:
        automatic_start(args.firmware, args.output, args.image, args.automatic_start, args.version)
