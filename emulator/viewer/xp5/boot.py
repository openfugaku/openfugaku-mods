"""Cache one strict XP5 cold boot to a drawn REC screen per set of boot inputs.

A child process writes an exact session keyframe. Other walkthroughs reopen the same
checked run configuration and restore it. The cache key includes update and native
digests, graph and boot code inputs, and the declared settings and physical inputs.
A strict boot that fails to reach REC is recorded under the same key.
"""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time
from tools import stock_facts

ROOT = Path(__file__).resolve().parents[3]
SNAPSHOT = 'boot.emusnap'
STATE = 'boot.json'
FAILURE = 'failure.json'
LOG = 'boot.log'
USED = '.used'
UPDATE_VARIABLE = 'FUJIMOD_ORIGINAL_UPDATE'
# A saved image of a camera's internal flash (an owner's backup) that replaces the update-derived
# flash contents. Its digest enters the boot key; the path and the bytes stay with the caller.
FLASH_IMAGE_VARIABLE = 'FUJIMOD_FLASH_IMAGE'
# Boots no run has asked for in this long are removed beside a new one (each is ~0.5 GB).
BOOT_KEEP_SECONDS = 24 * 3600
BOOT_MODULE = f'{__package__}.boot'
# The camera's picture options, named as in the FujiMod camera description: the picture,
# its brightness in stops and the lens position at which it is in focus.
PICTURE_OPTIONS = ('picture', 'picture_ev', 'picture_focus')
# The boot files of an SD boot v2 card, in the order the mask ROM and its stage take them.


def _soc_id(body):
    """The processor a catalog body is built around."""
    from tools import catalog_records
    return catalog_records.body(body)['soc_id']


def catalog_inputs(catalog):
    """Graph inputs selected by the checked walkthrough profile."""
    selection = catalog.profile.selection
    body = selection.configuration['body_id']
    if body != catalog.data['body_id']:
        raise ValueError('Walkthrough body differs from the selected boot graph')
    from tools import catalog_records
    soc = _soc_id(body)
    if soc != __package__.rsplit('.', 1)[-1]:
        raise ValueError('Walkthrough boot graph requires an XP5 body')
    paths = (catalog_records.firmware_directory(catalog.firmware_id),
             catalog_records.body_directory(body),
             catalog_records.processor_directory(soc),
             selection.paths[0].parent)
    if missing := next((path for path in paths if not path.is_dir()), None):
        raise ValueError(f'Missing boot graph input {missing.relative_to(ROOT)}')
    return paths + tuple(path for path in selection.paths[1:]
                         if not path.is_relative_to(paths[-1]))


class BootFailed(RuntimeError):
    """The strict cold boot did not reach a drawn REC screen; `frame` is the last LCD frame."""

    def __init__(self, message, frame=None):
        super().__init__(message)
        self.frame = frame


def frame_png(frame):
    import numpy as np
    from fujimod.recording import Frame
    rgba = np.frombuffer(bytes(frame['rgba']), np.uint8).reshape(frame['height'], frame['width'], 4)
    return Frame.rgb(frame['width'], frame['height'], rgba[..., :3].tobytes()).png()


def _sha256(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as stream:
        for block in iter(lambda: stream.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def _tree_digest(paths):
    digest = hashlib.sha256()
    for name in paths:
        base = ROOT / name
        files = sorted(path for path in base.rglob('*') if path.is_file()) if base.is_dir() else [base]
        for path in files:
            digest.update(path.relative_to(ROOT).as_posix().encode() + b'\0')
            digest.update(bytes.fromhex(_sha256(path)))
    return digest.hexdigest()


def update_file(entry):
    """The original update file: the registry's copy when materialized, else the caller's copy
    named by FUJIMOD_ORIGINAL_UPDATE. Either must have the registered size and digest."""
    from tools import firmware_registry as registry
    source = entry['source']
    candidates = [registry.relative_registry_path(source['path'], root=registry.ROOT)]
    if os.environ.get(UPDATE_VARIABLE):
        candidates.insert(0, Path(os.environ[UPDATE_VARIABLE]).expanduser())
    for path in candidates:
        if path.is_file() and path.stat().st_size == source['size'] and _sha256(path) == source['sha256']:
            return path.resolve()
    raise ValueError(f'No original update file for {entry["id"]}: set {UPDATE_VARIABLE} to the stock '
                     f'{source["filename"]} (SHA-256 {source["sha256"]})')


def flash_image():
    """The caller's internal-flash image named by FUJIMOD_FLASH_IMAGE, or None."""
    value = os.environ.get(FLASH_IMAGE_VARIABLE)
    if not value:
        return None
    path = Path(value).expanduser().resolve()
    if not path.is_file() or path.stat().st_size == 0 or path.stat().st_size % 0x1000:
        raise ValueError(f'{FLASH_IMAGE_VARIABLE} must name a flash image of whole 4 KiB pages: {path}')
    return path


def _flash_image_fields():
    path = flash_image()
    return {} if path is None else dict(flash_image=str(path), flash_image_sha256=_sha256(path))


def sd_start(firmware_id, card, *, filesystem='fat32'):
    """The SD card start of a FujiMod image card (`tools.sd_boot.xp5_mods` output in `card`) as a
    spec section: the start overlay, the mask ROM, the card's boot files by digest and the build's
    immutable ranges and hook words that must be in RAM when REC holds.

    The card is an SD boot v1 card (`marble_init.bin`, `ffboot.bin`) or an SD boot v2 card
    (`marble_init.bin`, `FUJIMOD.BIN`); the section's `files` name the one it is.

    The mask ROM and the stage file start the camera instead of the flash loader; the REC
    keyframe taken from this start therefore carries the image's boot-time provider words.
    `filesystem` (`fat32` or `exfat`) formats the SD card image an SD boot v2 card starts from."""
    from tools import firmware_registry as registry
    from tools.bringup import xp5_install
    from tools.sd_boot import xp5_mods
    start = xp5_install.SD_STARTS.get(firmware_id)
    if start is None:
        raise ValueError(f'{firmware_id} declares no SD card start (tools.bringup.xp5_install.SD_STARTS)')
    card = Path(card).resolve()
    record = json.loads((card / 'manifest.json').read_text())
    version = {xp5_mods.SCHEMA: 1, xp5_mods.SCHEMA_V2: 2}.get(record.get('schema'))
    if version is None or record['firmware'] != firmware_id:
        raise ValueError(f'{card} is not a FujiMod XP5 image card of {firmware_id} (tools.sd_boot.xp5_mods)')
    if filesystem not in ('fat32', 'exfat') or (version == 1 and filesystem != 'fat32'):
        raise ValueError(f'An SD boot v{version} start takes no {filesystem} SD card image')
    names = xp5_install.CARD_FILES if version == 1 else xp5_mods.V2_FILES
    files = {name: _sha256(card / name) for name in names}
    if files != {name: record['files'][name]['sha256'] for name in files}:
        raise ValueError(f'{card} holds other boot files than its manifest names')
    rom = registry.boot_rom_path(registry.load(start.boot_rom))
    return dict(overlay=start.overlay, boot_rom=str(rom), boot_rom_sha256=_sha256(rom),
                boot_rom_body=start.boot_rom_body, load_instructions=start.load_instructions,
                engine=start.engine, power_registers=[list(pair) for pair in start.power_registers],
                files=files, directory=str(card),
                **({} if filesystem == 'fat32' else dict(filesystem=filesystem)),
                mods={name: record['mods'][name] for name in ('manifest_sha256', 'immutable', 'words')})


def sd_boot_v2(sd_start):
    """Whether an `sd_start` section is an SD boot v2 card."""
    from tools.sd_boot import xp5_mods
    return release_start(sd_start) or set(sd_start['files']) == set(xp5_mods.V2_FILES)


def release_start(sd_start):
    """Whether an `sd_start` section is the SD card of a FujiMod bundle (`release_sd_start`)."""
    return 'bundle' in sd_start


CARD_IMAGE = 'sd-card.img'
GUIDE_FILES = 'guide-files'


def release_sd_start(firmware_id, card, guide_files=None):
    """The SD card start of an SD boot v2 card with a mod bundle (`tools.sd_boot.xp5_mods.compose_v2`
    output in `card`, the `sd-card` directory of a FujiMod bundle) as a spec section: the start
    overlay, the mask ROM, every file of the SD card by digest, and the hook words that tell when
    the start is complete.

    The mask ROM runs the card's first file and that loader starts the stock firmware with the
    resident loader in RAM; after REC the resident loader reads the bundle from the SD card and
    writes its hook words last. The keyframe of this start is therefore taken when REC holds with
    every word of both lists at the mod's value: the state a camera started from this card is in.

    `guide_files` are the SD card files a guide declares (its settings fixture, for one): an owner's
    files beside the release's on the same card. They join the card by digest, so a start is kept
    per set of them; `prepare` is given their bytes. `sd_start()` is the start of a
    `tools.sd_boot.xp5_mods` image card, whose words the stage file writes itself."""
    from tools import firmware_registry as registry
    from tools.bringup import xp5_install
    from tools.bringup.xp5_sd_boot_v2_release_check import INSTALL_INSTRUCTIONS, INSTALL_SECONDS, card_files
    from tools.sd_boot import xe5_mod_bundle
    start = xp5_install.SD_STARTS.get(firmware_id)
    if start is None:
        raise ValueError(f'{firmware_id} declares no SD card start (tools.bringup.xp5_install.SD_STARTS)')
    card = Path(card).resolve()
    files, record = card_files(card, firmware_id)
    packed = xe5_mod_bundle.unpack(files[record['bundle']['path']], firmware_id)
    rom = registry.boot_rom_path(registry.load(start.boot_rom))
    guide_files = {name: bytes(data) for name, data in (guide_files or {}).items()}
    taken = {name.upper() for name in files}
    if clash := sorted(name for name in guide_files if name.upper() in taken or name.upper().endswith('.DAT')):
        raise ValueError(f'A guide may not replace a file of the release\'s SD card or add an update file: {clash}')
    return dict(overlay=start.overlay, boot_rom=str(rom), boot_rom_sha256=_sha256(rom),
                guide_files={name: registry.sha256(data) for name, data in sorted(guide_files.items())},
                boot_rom_body=start.boot_rom_body, load_instructions=start.load_instructions,
                engine=start.engine, power_registers=[list(pair) for pair in start.power_registers],
                directory=str(card), files={name: registry.sha256(data) for name, data in sorted(files.items())},
                bundle=dict(path=record['bundle']['path'], manifest_sha256=record['bundle']['manifest_sha256']),
                loader_words=[[int(row[key], 16) for key in ('address', 'old', 'new')]
                              for row in record['mods']['words']],
                bundle_words=[[word.site, word.old_word, word.new_word] for word in packed.words],
                install_seconds=INSTALL_SECONDS, install_instructions=INSTALL_INSTRUCTIONS)


def _start_overlays(overlays, sd_start):
    """The run overlays of an SD card start: a configuration has one start, so the SD card start
    overlay takes the place of the profile's own start overlay (a setup start, for one)."""
    from tools.emulator.prepare.run_configuration import overlay
    return [name for name in overlays if overlay(name)['change']['kind'] != 'start'] + [sd_start['overlay']]


def spec(catalog, update, *, camera_settings=None, sd_start=None, card_files=None,
         captured_settings=None):
    """The boot inputs as one JSON-serializable document; its digest is the cache key.

    `camera_settings` are saved settings a run needs beyond the catalog's (a RAM trial's debug
    access and AUTO POWER OFF); they replace the catalog's values of the same names.
    `captured_settings` are an owner's saved settings; the catalog's declared values replace them.
    `sd_start` (see `sd_start()` and `release_sd_start()`) starts the camera from a FujiMod SD
    card through the mask ROM instead of the flash loader, under the catalog's execution policy."""
    from fujimod import _native
    from tools.emulator.prepare import xp5
    data = catalog.data
    boot, execution = data['boot'], data['execution']
    profile = catalog.profile.boot_inputs
    slots = data['observation']['card_slots']
    count = len(slots['nodes'])
    if count not in (1, 2) or (count == 2) != ('selection' in slots):
        raise ValueError(f'{data["body_id"]} SD slots require a selection contract only for two slots')
    if count == 1 and boot.get('second_card_files'):
        raise ValueError(f'{data["body_id"]} declares SD card files for an absent second slot')
    environment = dict(boot['environment'])
    if sd_start is not None and sd_start['power_registers']:
        from tools.bringup.xp5_install import power_environment
        environment['XT5_POWER_REGISTERS'] = power_environment(sd_start['power_registers'])
    if sd_start is not None and (sd_boot_v2(sd_start) or sd_start['engine'] == 'unicorn'):
        # One engine from the ROM to REC, as the SD boot v2 emulator gates run it: the mask ROM
        # starts at EL3 and FujiMod refuses the later handover to Dynarmic A64 for this start.
        environment['FUJIMOD_XP5_DYNARMIC_A64'] = '0'
    return dict(
        schema=1, firmware_id=catalog.firmware_id, body_id=data['body_id'],
        soc_id=_soc_id(data['body_id']),
        update_sha256=catalog.entry['source']['sha256'], update=str(update),
        configuration_id=profile['configuration_id'],
        overlays=(list(profile['overlays']) if sd_start is None
                  else _start_overlays(profile['overlays'], sd_start) if release_start(sd_start)
                  else list(profile['overlays']) + [sd_start['overlay']]),
        engine=(sd_start or {}).get('engine') or execution['engine'],
        execution_policy=execution['execution_policy'],
        quantum=execution['scheduling_quantum'], step_instructions=execution['step_instructions'],
        budget=boot['budget'] + (0 if sd_start is None else sd_start['load_instructions']),
        rec_settle_seconds=boot['rec_settle_seconds'], ready_seconds=boot['ready_seconds'],
        camera_settings={**(captured_settings or {}), **boot['camera_settings'], **(camera_settings or {})},
        environment=environment,
        picture={name: boot[name] for name in PICTURE_OPTIONS if name in boot},
        positions={control: data['inputs']['positions'][control]['positions'][position]
                   for control, position in boot['positions'].items()},
        dials={control: data['inputs']['positions'][control]['dial'] for control in boot['positions']},
        # An SD card start carries the startup files only (the board refuses any other card file).
        card_files={} if sd_start is not None else dict(boot['card_files']),
        **({'card_files_sha256': {name: hashlib.sha256(data).hexdigest()
                                  for name, data in sorted(card_files.items())}}
           if card_files else {}),
        **({'second_card_files': dict(boot['second_card_files'])} if count == 2 else {}),
        **_flash_image_fields(),
        **({} if sd_start is None else dict(sd_start=sd_start)),
        display_output=data['observation']['display_output'],
        record_mode=catalog.modes['record'], ui_mode=_ui_mode_address(catalog),
        native_sha256=_sha256(_native.__file__), catalog_inputs=_tree_digest(catalog_inputs(catalog)),
        code=_tree_digest([Path(__file__).resolve(), Path(xp5.__file__).resolve()]))


def _ui_mode_address(catalog):
    facts = catalog.facts if catalog.facts is not None else json.loads(
        stock_facts.firmware_file(catalog.entry, 'facts.json').read_bytes())
    row = facts['facts']['ui_mode']
    if not row.get('locator') or type(row.get('value')) is not int:
        raise ValueError(f'{catalog.data["body_id"]} walkthroughs require the located UI mode word')
    return row['value']


def key(document):
    """The cache key: every input except where the caller keeps its files (their digests are in)."""
    inputs = {k: v for k, v in document.items() if k not in ('update', 'flash_image')}
    if 'sd_start' in inputs:
        inputs['sd_start'] = {k: v for k, v in inputs['sd_start'].items() if k not in ('directory', 'boot_rom')}
    return hashlib.sha256(json.dumps(inputs, sort_keys=True).encode()).hexdigest()[:24]


def directory(document):
    from decomp.tools import build
    return Path(build.build_root()).resolve() / f'walkthrough-boot-{document["soc_id"]}' / key(document)


def apply_environment(values):
    """Set the declared emulator inputs for the rest of this process.

    The emulator reads some of them when the board is built and others later (the still and
    movie paths when a frame is drawn), so they stay set; a caller value that differs is refused."""
    for name, value in values.items():
        current = os.environ.get(name)
        if current is not None and current != value:
            raise ValueError(f'{name}={current!r} differs from the walkthrough catalog ({value!r})')
    os.environ.update(values)


def apply_picture(native, picture):
    """Show the declared picture options on a board. They belong to the board, not the process,
    and no checkpoint holds them, so every opened board, cold or restored, is given them."""
    if 'picture' in picture:
        native.set_scene_picture(picture['picture'])
    if 'picture_ev' in picture:
        native.set_scene_ev(picture['picture_ev'])
    if 'picture_focus' in picture:
        native.set_scene_focus(picture['picture_focus'])


def card_paths(document, destination, *, slot=1):
    """Write the declared card files of a slot under `destination` and return SD card name -> path."""
    destination = Path(destination)
    paths = {}
    files, folder = {1: ('card_files', 'sd-card'), 2: ('second_card_files', 'sd-card-2')}[slot]
    if slot == 2 and files not in document:
        return None
    for name, text in sorted(document[files].items()):
        path = destination / folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        if not path.exists() or path.read_text() != text:
            path.write_text(text)
        paths[name] = str(path)
    if slot == 1 and 'sd_start' in document and not release_start(document['sd_start']):
        # The mask ROM runs the first file and that stage loads the second; both stay where the
        # composer wrote them (the RAM image is ~97 MB).
        # In the start's order, not the document's: the spec file is written with sorted keys and
        # the board's wiring digest depends on the order the files are given.
        from tools.bringup.xp5_install import CARD_FILES
        from tools.sd_boot import xp5_mods
        for name in (xp5_mods.V2_FILES if sd_boot_v2(document['sd_start']) else CARD_FILES):
            paths[name] = str(Path(document['sd_start']['directory']) / name)
    if slot == 1 and 'card_files_sha256' in document:
        for name, digest in sorted(document['card_files_sha256'].items()):
            source = destination / 'sd-card-inputs' / name
            if not source.is_file() or _sha256(source) != digest:
                raise ValueError(f'Missing or mismatched preboot card file {name}')
            path = destination / folder / name
            path.parent.mkdir(parents=True, exist_ok=True)
            if not path.exists() or _sha256(path) != digest:
                path.write_bytes(source.read_bytes())
            paths[name] = str(path)
    return paths


def sd_boot_image(card, destination, filesystem='fat32'):
    """The slot 1 SD card of an SD boot v2 start as one image: the board's card start takes only
    the ROM's two boot files by name, so the declared card files travel inside the image."""
    from fujimod.emulator.media import format_card, write_card_image
    image = Path(destination) / 'sd-card.img'
    image.unlink(missing_ok=True)   # each start takes a fresh SD card
    write_card_image(format_card([(name, Path(path).read_bytes()) for name, path in card.items()],
                                 filesystem=filesystem), image)
    return str(image)


def card_image(document, destination):
    """The FAT32 image of an SD card start's card under `destination`, written once: every file of
    the card directory at its card path, checked against the digests of the spec."""
    from fujimod.emulator.media import format_card, write_card_image
    start = document['sd_start']
    path = Path(destination) / CARD_IMAGE
    if not path.exists():
        files = {name: (Path(start['directory']) / name).read_bytes() for name in start['files']}
        files.update((name, (Path(destination) / GUIDE_FILES / name).read_bytes()) for name in start['guide_files'])
        expected = start['files'] | start['guide_files']
        changed = [name for name, data in files.items() if hashlib.sha256(data).hexdigest() != expected[name]]
        if changed:
            raise ValueError(f'{start["directory"]} changed since the boot inputs were read: ' + ', '.join(changed))
        staged = path.with_name(f'{path.name}.{os.getpid()}')
        write_card_image(format_card(sorted(files.items())), staged)
        staged.rename(path)
    return path


def open_board(document, card, *, second_card=None, power_on=True):
    """The XP5 session for these inputs: `card` in slot 1 and `second_card` in slot 2. A cold
    start queues the power-on positions through the switch panel at guest time zero. A board
    that restores a keyframe takes its positions from it (`power_on=False`). For a release SD
    card start `card` is the path of the card's image (`card_image`); every SD card start begins
    in the mask ROM."""
    from tools.emulator.prepare.xp5 import Xp5Board
    apply_environment(document['environment'])
    start = document.get('sd_start')
    slot = ({'card_image': card} if start is not None and release_start(start) else
            {'card_image': sd_boot_image(card, directory(document), start.get('filesystem', 'fat32'))}
            if start is not None and sd_boot_v2(start) else {'card_files': card})
    board = Xp5Board(configuration_id=document['configuration_id'], overlays=document['overlays'],
                     quantum=document['quantum'], engine=document['engine'], update=document['update'],
                     camera_settings=document['camera_settings'] or None, **slot,
                     **({'boot_rom': document['sd_start']['boot_rom']} if 'sd_start' in document else {}),
                     **({'flash_seeds': [(0, document['flash_image'])]} if document.get('flash_image') else {}),
                     **({'second_card_files': second_card} if second_card is not None else {}),
                     execution_policy=document['execution_policy'])
    apply_picture(board._native, document['picture'])
    for control, position in (document['positions'].items() if power_on else ()):
        board.set_position(document['dials'][control], position, at=board.virtual_ticks)
    return board


def drawn(frame):
    """A scanned-out frame with a drawn picture: neither one flat color nor black.

    The failing strict boots hold REC on a flat grey LCD, so the UI mode alone cannot tell
    the shooting screen from a hung start."""
    rgba = bytes(frame['rgba'])
    samples = [rgba[index:index + 3] for index in range(0, len(rgba), 4 * 61)]
    if not samples:
        return False
    first = samples[0]
    differing = sum(sample != first for sample in samples)
    lit = sum(max(sample) > 24 for sample in samples)
    return differing * 20 > len(samples) and lit * 10 > len(samples)


def _word_states(board, words):
    """Each hook word of an SD card start as 'mod', 'stock' or the other value it holds."""
    states = []
    for address, old, new in words:
        value = int.from_bytes(bytes(board.read_memory(address, 4)), 'little')
        states.append('mod' if value == new else 'stock' if value == old else hex(value))
    return states


def cold_boot(document, card, *, second_card=None, log=print):
    """Run the strict cold boot until REC holds a drawn frame for the settle time.

    Returns (board, evidence); raises BootFailed with the observed state otherwise."""
    board = open_board(document, card, second_card=second_card)
    start, rec = document.get('sd_start'), None
    release = start is not None and release_start(start)
    budget = document['budget'] + (start['install_instructions'] if release else 0)
    placement = None
    if start is not None and not release:
        from tools.bringup.xp5_install import ModPlacement
        placement = ModPlacement(dict(mods=dict(start['mods'], variables=[])))
    origin = board.instructions
    record, address = document['record_mode'], document['ui_mode']
    settle = round(document['rec_settle_seconds'] * 1_000_000_000)
    held, latest, history = None, None, []
    last_report = 0
    while board.instructions - origin < budget:
        board.run(document['step_instructions'])
        if board.failure is not None:
            raise BootFailed(f'Strict execution failed: {board.failure["message"]}')
        for frame in board.scanout_frames():
            if frame['output'] == document['display_output']:
                latest = dict(frame, virtual_ticks=board.virtual_ticks)
        mode = board.read_memory(address, 1)[0]
        if placement is not None:
            placement.observe(board)
        if not history or history[-1][1] != mode:
            history.append((board.virtual_ticks // 1_000_000, mode))
        ready = mode == record and latest is not None and drawn(latest)
        held = (held or board.virtual_ticks) if ready else None
        if (held is not None and board.virtual_ticks - held >= settle
                and board.virtual_ticks >= document['ready_seconds'] * 1_000_000_000):
            if placement is not None and not placement.placed():
                # Stock reloads a section after the image is placed,
                # so a word that is stock when REC holds is not installed by this start.
                raise BootFailed('The FujiMod image is not in RAM at REC: ' + json.dumps(placement.last), latest)
            if release:
                rec = rec or dict(instructions=board.instructions - origin, virtual_ticks=board.virtual_ticks)
                states = dict(loader_words=_word_states(board, start['loader_words']),
                              bundle_words=_word_states(board, start['bundle_words']))
                if any(state != 'mod' for group in states.values() for state in group):
                    # The resident loader reads the bundle some seconds after the SD card is mounted.
                    if (board.virtual_ticks - rec['virtual_ticks'] < start['install_seconds'] * 1_000_000_000
                            and board.instructions - origin - rec['instructions'] < start['install_instructions']):
                        continue
                    raise BootFailed('The SD card start reached REC and its mods are not installed: '
                                     + json.dumps(states), latest)
            evidence = dict(instructions=board.instructions - origin, virtual_ticks=board.virtual_ticks,
                            rec_drawn_ticks=held, frame_sequence=latest['sequence'],
                            mode_history=history,
                            **({} if placement is None else dict(sd_start=dict(
                                manifest_sha256=document['sd_start']['mods']['manifest_sha256'],
                                files=document['sd_start']['files'], placement=placement.report()))),
                            **({} if not release else dict(sd_start=dict(
                                rec=rec, files=start['files'], bundle=start['bundle'],
                                loader_words=len(start['loader_words']),
                                bundle_words=len(start['bundle_words'])))))
            return board, evidence
        if board.virtual_ticks - last_report >= 10_000_000_000:
            last_report = board.virtual_ticks
            log(f'boot: {board.virtual_ticks / 1e9:.1f} guest s, {board.instructions - origin} '
                f'instructions, mode {mode}, drawn {latest is not None and drawn(latest)}')
    raise BootFailed('REC with a drawn display did not hold within the boot budget: ' + json.dumps(dict(
        instructions=board.instructions - origin, virtual_ticks=board.virtual_ticks,
        ui_mode=board.read_memory(address, 1)[0], mode_history=history,
        frame=None if latest is None else dict(sequence=latest['sequence'], drawn=drawn(latest)))), latest)


def produce(spec_path, output):
    """Child-process entry: boot once and write the keyframe, or the failure record."""
    document = json.loads(Path(spec_path).read_text())
    output = Path(output)
    card = (card_image(document, output) if 'sd_start' in document and release_start(document['sd_start'])
            else card_paths(document, output))
    second_card = card_paths(document, output, slot=2)
    started = time.time()
    try:
        board, evidence = cold_boot(document, card, second_card=second_card,
                                    log=lambda text: print(text, flush=True))
    except BootFailed as error:
        if error.frame is not None:
            (output / 'last.png').write_bytes(frame_png(error.frame))
        (output / FAILURE).write_text(json.dumps(dict(error=str(error), host_seconds=time.time() - started,
                                                      spec=document), indent=1) + '\n')
        print('boot failed: ' + str(error)[:400], flush=True)
        return 1
    archive = board.checkpoint().to_bytes()
    staged = output / (SNAPSHOT + '.tmp')
    staged.write_bytes(archive)
    staged.rename(output / SNAPSHOT)
    (output / STATE).write_text(json.dumps(dict(evidence=evidence, host_seconds=time.time() - started,
                                                spec=document), indent=1) + '\n')
    board.close()
    print(f'boot ready: {evidence["instructions"]} instructions, {evidence["virtual_ticks"] / 1e9:.1f} guest s',
          flush=True)
    return 0


def _prune(current, now=None):
    """Remove the cache folders beside `current` that nothing used for BOOT_KEEP_SECONDS.

    Only a folder with this cache's USED stamp is removed: whatever else lies beside
    `current` belongs to someone else."""
    now = time.time() if now is None else now
    for other in sorted(current.parent.iterdir()):
        if other == current or not other.is_dir():
            continue
        try:
            used = (other / USED).stat().st_mtime
        except OSError:
            continue        # not a folder of this cache, or one another process just removed
        if now - used >= BOOT_KEEP_SECONDS:
            shutil.rmtree(other, ignore_errors=True)


def prepare(document, guide_files=None, *, card_files=None):
    """The directory holding the shared boot keyframe for these inputs, booting it when absent.

    The boot runs in a child process, outside the walkthrough's CPU limit. A recorded strict
    failure for the same inputs raises BootFailed without booting again. `guide_files` are the
    bytes of a release SD card start's guide files (`release_sd_start`), kept beside the keyframe."""
    from decomp.tools.build_gc import directory_lock
    workspace = directory(document)
    with directory_lock(workspace, name='.boot.lock'):
        (workspace / USED).touch()
        for name, data in (guide_files or {}).items():
            path = workspace / GUIDE_FILES / name
            if not path.exists():
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
        if card_files:
            for name, data in sorted(card_files.items()):
                target = workspace / 'sd-card-inputs' / name
                target.parent.mkdir(parents=True, exist_ok=True)
                if not target.is_file() or _sha256(target) != hashlib.sha256(data).hexdigest():
                    target.write_bytes(data)
        if (workspace / FAILURE).exists():
            failure = json.loads((workspace / FAILURE).read_text())
            raise BootFailed(failure['error'] + f' (recorded strict boot result, key {workspace.name})')
        if not (workspace / SNAPSHOT).exists():
            spec_path = workspace / 'spec.json'
            spec_path.write_text(json.dumps(document, sort_keys=True, indent=1) + '\n')
            with open(workspace / LOG, 'w') as log:
                result = subprocess.run([sys.executable, '-m', BOOT_MODULE, 'produce',
                                         str(spec_path), str(workspace)],
                                        cwd=ROOT, stdout=log, stderr=subprocess.STDOUT,
                                        env=dict(os.environ, PYTHONPATH=os.pathsep.join(
                                            [str(ROOT / 'fujimod/bindings/python/python'), str(ROOT),
                                             os.environ.get('PYTHONPATH', '')])))
            if (workspace / FAILURE).exists():
                failure = json.loads((workspace / FAILURE).read_text())
                raise BootFailed(failure['error'])
            if result.returncode or not (workspace / SNAPSHOT).exists():
                tail = (workspace / LOG).read_text()[-2000:]
                raise RuntimeError(f'{document["body_id"]} boot process failed (exit {result.returncode}): {tail}')
        _prune(workspace)
    return workspace


def restore(board, workspace):
    """Restore the shared keyframe into a board opened with the same inputs."""
    from fujimod._native.emulator import Checkpoint
    board.restore_checkpoint(Checkpoint.from_bytes((Path(workspace) / SNAPSHOT).read_bytes()))
    return json.loads((Path(workspace) / STATE).read_text())


if __name__ == '__main__':
    command, *arguments = sys.argv[1:]
    if command != 'produce':
        raise SystemExit(f'usage: python -m {BOOT_MODULE} produce SPEC OUTPUT')
    raise SystemExit(produce(*arguments))
