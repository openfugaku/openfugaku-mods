"""Ninja edges for the walkthrough camera's SD boot v2 card and shared boot.

`card` builds the release SD card (FFBOOT.BIN, FFSYS.BIN, FM_EXR2.BIN,
manifests and store) from a mod image. `boot` boots a camera from that card
through the boot ROM once and writes the prepared post-boot state: the
native core archive and the camera's plain-data fields. Every process that
opens a camera with the same inputs imports it instead of booting.
The archive is compressed on disk so a catalog with several preboot
fixtures can keep its shared boots without storing a full RAM image each.

Each producer writes a depfile naming every repository Python module it
imported, so a change to the boot code rebuilds the snapshot. The card's Rust
and loader inputs are every tracked file of their source directories.
"""
from __future__ import annotations
from tools.walkthroughs.card_json import card_json

from compression import zstd
from dataclasses import dataclass
import hashlib
import json
import pickle
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CARD_SOURCES = ('tools/sd-card-loaders', 'firmware/exr-processor/sd-boot-v2-stage1-sd-card',
                'firmware/exr-processor/sd-boot-v2-stage2', 'firmware/exr-processor/sd-boot-v2-stage3',
                'fujimod/crates/recovery', 'fujimod/crates/firmware', 'tools/sd_v2_build.py')
CARD_LIST = 'files.json'
PREPARED_CARD = 'walkthrough-card'
CARD_RECEIPT = 'card-receipt.json'
# A release confirms itself through this mod; without it the camera falls back
# to stock after two boots, so the release builder refuses an image without it.
RUNTIME_MOD = ROOT / 'decomp/mods/sd-boot-v2-runtime'
SNAPSHOT = 'boot.emusnap'
STATE = 'state.pickle'
USED = '.used'
# Every image and card content makes its own boot. One no run has asked for
# in this long is rebuilt if wanted again.
BOOT_KEEP_SECONDS = 6 * 3600


@dataclass(frozen=True)
class CardRequest:
    """The release SD card of a mod image: a built image path or its mod request."""
    firmware: str
    image: object


@dataclass(frozen=True)
class BootRequest:
    """A camera boot: the image, its card and the camera's construction inputs.

    `spec` is the JSON text the camera writes; card file bytes live in
    `files`, a directory the camera fills before requesting the build."""
    spec: str
    files: str


def release_image_request(specs, **options):
    """A mod image request whose image can be packaged as a release SD card:
    the confirming runtime mod and region overrides, as a release build has."""
    from decomp.tools import mod_ninja
    specs = tuple(map(str, specs))
    if not any(spec == RUNTIME_MOD.name or Path(spec).resolve() == RUNTIME_MOD for spec in specs):
        specs += (str(RUNTIME_MOD),)
    # Walkthroughs must exercise every requested mod, even when the source
    # request came from a release selector that permits unavailable mods.
    return mod_ninja.Request(specs, **dict(options, mode='image', in_place=False, require_all=True))


def _identity(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True).encode()).hexdigest()[:24]


def _workspace(kind, key):
    from decomp.tools import build
    from decomp.tools.ninja_graph import NinjaWorkspace
    return NinjaWorkspace(Path(build.build_root()).resolve() / 'ninja' / f'walkthrough-{kind}' / key)


def _tracked(paths):
    listed = subprocess.run(['git', '-C', str(ROOT), 'ls-files', '-z', '--', *paths],
                            check=True, capture_output=True).stdout
    return [ROOT / name for name in listed.decode().split('\0') if name and (ROOT / name).is_file()]


def _image_files(image):
    image = Path(image)
    return sorted(path for path in image.rglob('*')
                  if path.relative_to(image).parts[0] != PREPARED_CARD and path.is_file())


def _image_digest(image):
    """The image's content: a republished generation of the same bytes matches."""
    digest = hashlib.sha256()
    for path in _image_files(image):
        digest.update(path.relative_to(image).as_posix().encode() + b'\0')
        with path.open('rb') as stream:
            digest.update(hashlib.file_digest(stream, 'sha256').digest())
    return digest.hexdigest()


def _image_inputs(directory, image, digest):
    """The image's content digest, the edge's input, and where its current
    generation is, which producers read but which never reruns an edge."""
    from decomp.tools.ninja_graph import write_if_changed
    directory.mkdir(parents=True, exist_ok=True)
    content, location = directory / 'image.sha256', directory / 'image.path'
    write_if_changed(content, digest + '\n')
    write_if_changed(location, str(image) + '\n')
    return content, location


def _image_at(location):
    return Path(Path(location).read_text().strip())


def _run(workspace, graph_name, graph, target):
    with workspace.locked() as run:
        _build(run, graph_name, graph, target)


def _build(run, graph_name, graph, target):
    run.register(graph_name, graph)
    try:
        run.build(target, capture_output=True)
    except subprocess.CalledProcessError as error:
        raise RuntimeError(f'{graph_name} failed:\n{error.stdout or ""}{error.stderr or ""}') from error


def _graph(directory, action, output, inputs, *, additional_outputs=()):
    from decomp.tools.ninja_graph import Graph, PYTHON
    graph = Graph(ROOT)
    # Name the depfile explicitly: the rule's $out expands to every output, so
    # depfile = $out.d would also spell the state file's path and leave a
    # stray directory behind instead of reading the snapshot's depfile.
    graph.rule('walkthrough_boot', '$action', depfile=str(output) + '.d')
    graph.edge([output, *additional_outputs], 'walkthrough_boot', inputs,
               variables=dict(action=shlex.join([str(PYTHON), '-m', 'tools.walkthroughs.boot_ninja', *action])))
    return graph


def card(request: CardRequest) -> Path:
    """The directory holding the release SD card's files for `request.image`."""
    image = request.image
    if not isinstance(image, (str, Path)):
        from decomp.tools import mod_ninja
        image = mod_ninja.build(release_image_request(image.specs, **{
            key: value for key, value in vars(image).items() if key not in ('specs', 'mode', 'in_place')}))
    image = Path(image).resolve()
    from tools.sd_v2_build import settings_codecs_for_image
    settings_generated = settings_codecs_for_image(request.firmware, image)
    settings_inputs = [settings_generated.parent / 'materialized.json',
                       *sorted(path for path in settings_generated.iterdir() if path.is_file())]
    digest = _image_digest(image)
    workspace = _workspace('card', _identity([request.firmware, digest,
                                               str(settings_generated)]))
    directory = workspace.directory / 'card'
    output = workspace.directory / CARD_LIST
    content, location = _image_inputs(workspace.directory, image, digest)
    graph = _graph(workspace.directory,
                   ['card', request.firmware, str(location), str(directory), str(output),
                    str(settings_generated)],
                   output, [content, *settings_inputs, *_tracked(CARD_SOURCES)])
    _run(workspace, 'card', graph, output)
    return directory


def release_card_files(firmware, image) -> dict[str, bytes] | None:
    """The SD card of the release bundle whose linked image is `image`, or
    None when `image` is not a release bundle's.

    Release bundles already contain the SD card for this exact linked image.
    Verify the receipt and boot those bytes, including the loaders, without
    regenerating a second SD card from the current checkout."""
    image = Path(image)
    root = image.parent
    if image.name != 'mods' or not (root / 'fujimod.json').is_file():
        return None
    from tools import build_fujimod
    record = build_fujimod.verify(root)
    if record['selection']['target'] != firmware or record['image_mode'] != 'sd-boot-v2':
        raise ValueError('Release bundle does not match the requested SD boot v2 firmware')
    files = json.loads((root / 'sd-card.json').read_bytes())['files']
    return {name: (root / 'sd-card' / name).read_bytes() for name in files}


def card_files(request: CardRequest) -> dict[str, bytes]:
    if isinstance(request.image, (str, Path)):
        image = Path(request.image)
        if (files := release_card_files(request.firmware, image)) is not None:
            return files
        bundle = image/PREPARED_CARD
        if bundle.exists():
            return _prepared_card_files(request.firmware, image, bundle)
    directory = card(request)
    names = card_json((directory.parent / CARD_LIST).read_text())
    return {name: (directory / name).read_bytes() for name in names}


def export_card(firmware, image, files=None):
    """Copy the prepared card and its image receipt into a recording artifact.

    `files` is an SD card directory already built for this image (a release
    bundle's `sd-card/`); without it the card is built from the image."""
    image = Path(image)
    directory = Path(files) if files is not None else card(CardRequest(firmware, image))
    bundle = image/PREPARED_CARD
    shutil.copytree(directory, bundle/'files')
    files = {}
    for path in sorted((bundle/'files').rglob('*')):
        if path.is_file():
            with path.open('rb') as stream:
                files[path.relative_to(bundle/'files').as_posix()] = hashlib.file_digest(stream, 'sha256').hexdigest()
    (bundle/CARD_RECEIPT).write_text(json.dumps(
        dict(firmware=firmware, image_sha256=_image_digest(image), files=files), indent=2)+'\n')


def _prepared_card_files(firmware, image, bundle):
    root = bundle/'files'
    if bundle.is_symlink() or root.is_symlink():
        raise ValueError('Prepared SD card directory must be part of the recording artifact')
    receipt = card_json((bundle/CARD_RECEIPT).read_bytes())
    if receipt['firmware'] != firmware or receipt['image_sha256'] != _image_digest(image):
        raise ValueError('Prepared SD card does not describe this linked image')
    root = root.resolve()
    manifest = receipt['files']
    if not {'FFBOOT.BIN', 'FFSYS.BIN', 'FM_EXR2.BIN'} <= manifest.keys():
        raise ValueError('Prepared SD card is missing required boot files')
    actual = {path.relative_to(root).as_posix() for path in root.rglob('*') if path.is_file()}
    if actual != manifest.keys():
        raise ValueError('Prepared SD card files differ from its receipt')
    files = {}
    for name, expected in manifest.items():
        path = (root/name).resolve()
        if not path.is_relative_to(root) or path.relative_to(root).as_posix() != name:
            raise ValueError('Prepared SD card path escapes its archive: '+name)
        raw = path.read_bytes()
        if hashlib.sha256(raw).hexdigest() != expected:
            raise ValueError('Prepared SD card file hash differs: '+name)
        files[name] = raw
    return files


def _prune_boots(current, now=None):
    """Remove the boots beside `current` that no run has asked for lately."""
    now = time.time() if now is None else now
    removed = []
    for directory in sorted(current.parent.iterdir()):
        if directory == current or not directory.is_dir():
            continue
        stamp = directory / USED
        try:
            used = (stamp if stamp.exists() else directory).stat().st_mtime
        except OSError:
            continue
        if now - used >= BOOT_KEEP_SECONDS:
            shutil.rmtree(directory, ignore_errors=True)
            removed.append(directory)
    return removed


def boot(request: BootRequest) -> tuple[bytes, dict]:
    """Get a consistent copy of the shared checkpoint and its camera state."""
    spec = card_json(request.spec)
    files = Path(request.files)
    digest = {path.relative_to(files).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
              for path in sorted(files.rglob('*')) if path.is_file()}
    image = Path(spec.pop('build')).resolve()
    # The snapshot's dependencies are this checkout's modules and native
    # extension; another checkout (a slot) gets its own snapshot.
    image_digest = _image_digest(image)
    card_receipt = image/PREPARED_CARD/CARD_RECEIPT
    card_inputs = [card_receipt] if card_receipt.is_file() else []
    identity = [spec, digest, image_digest, str(ROOT)]
    if card_inputs:
        identity.append(hashlib.sha256(card_receipt.read_bytes()).hexdigest())
    workspace = _workspace('boot', _identity(identity))
    from decomp.tools.ninja_graph import write_if_changed
    with workspace.locked() as run:
        content, location = _image_inputs(workspace.directory, image, image_digest)
        recipe = workspace.directory / 'request.json'
        stored = workspace.directory / 'files'
        if not stored.is_dir():
            with tempfile.TemporaryDirectory(dir=workspace.directory) as temporary:
                staged = Path(temporary) / 'files'
                shutil.copytree(files, staged)
                staged.rename(stored)
        write_if_changed(recipe, json.dumps(spec, sort_keys=True, indent=1) + '\n')
        output = workspace.directory / SNAPSHOT
        state = workspace.directory / STATE
        inputs = [recipe, content, Path(__file__).resolve(), *card_inputs,
                  *sorted(path for path in stored.rglob('*') if path.is_file())]
        graph = _graph(workspace.directory, ['boot', str(recipe), str(location), str(stored), str(output)],
                       output, inputs, additional_outputs=[state])
        (workspace.directory / USED).touch()
        _build(run, 'boot', graph, output)
        compressed, metadata = output.read_bytes(), state.read_bytes()
    _prune_boots(workspace.directory)
    return zstd.decompress(compressed), pickle.loads(metadata)


def _write_depfile(output, extra=()):
    """Every repository module this process imported, and `extra`."""
    paths = set(map(Path, extra))
    for module in list(sys.modules.values()):
        name = getattr(module, '__file__', None)
        if name and Path(name).resolve().is_relative_to(ROOT) and '.venv' not in Path(name).parts:
            paths.add(Path(name).resolve())
    from decomp.tools.ninja_graph import escape
    text = escape(output, path=True) + ': ' + ' '.join(escape(p, path=True) for p in sorted(paths)) + '\n'
    Path(str(output) + '.d').write_text(text)


def _produce_card(firmware, location, directory, output, settings_generated):
    from tools import sd_v2_build
    image = _image_at(location)
    directory, output = Path(directory), Path(output)
    from decomp.tools import build
    from decomp.tools.build_gc import directory_lock
    # sd_v2_build writes stage 3 to one shared checkout path; card edges of
    # different images take turns.
    with (directory_lock(Path(build.build_root()) / 'ninja' / 'walkthrough-card', name='.stage3.lock'),
          tempfile.TemporaryDirectory(dir=output.parent) as temporary):
        sd_v2_build.build(firmware, temporary, image, settings_generated=settings_generated)
        built = Path(temporary) / 'sd-card'
        names = sorted(path.relative_to(built).as_posix() for path in built.rglob('*') if path.is_file())
        if directory.exists():
            shutil.rmtree(directory)
        built.rename(directory)
    _write_depfile(output, [ROOT / 'tools/sd_v2_build.py'])
    output.write_text(json.dumps(names, indent=1) + '\n')


def _produce_boot(recipe, location, files, output):
    from emulator.viewer.x70_110.walkthrough import X70Camera
    from tools.walkthroughs.inventory import Inventory
    spec = card_json(Path(recipe).read_text())
    files = Path(files)
    card = {path.relative_to(files).as_posix(): path.read_bytes()
            for path in sorted(files.rglob('*')) if path.is_file()}
    inventory = Inventory(_image_at(location))
    output = Path(output)
    with tempfile.TemporaryDirectory(dir=output.parent) as temporary:
        camera = X70Camera(inventory, Path(temporary) / 'camera', catalog=inventory.camera_catalog,
                           card_files=card, board_profile=spec['board_profile'],
                           settings_capture=spec['settings_capture'],
                           camera_settings=spec.get('camera_settings') or None,
                           board_options=spec['board_options'], shared_boot=False)
        state = camera.boot_state()
        archive = camera.board.checkpoint().to_bytes()
        references = getattr(getattr(camera.board, 'profile', None), 'reference_paths', {}) or {}
        camera.board.close()
    (output.parent / STATE).write_bytes(pickle.dumps(state))
    # The catalog parts define the booted device graph, so a catalog edit must
    # rebuild the snapshot even though no Python module changed.
    _write_depfile(output, [ROOT / path for path in references.values()
                            if isinstance(path, str) and (ROOT / path).is_file()])
    staged = output.with_suffix('.tmp')
    staged.write_bytes(zstd.compress(archive, options={
        zstd.CompressionParameter.compression_level: 1,
        zstd.CompressionParameter.checksum_flag: 1,
    }))
    staged.rename(output)


if __name__ == '__main__':
    kind, *arguments = sys.argv[1:]
    {'card': _produce_card, 'boot': _produce_boot}[kind](*arguments)
