"""Tier-1 boot of an XP5 SD boot v2 release bundle whose mods travel as an SD card bundle.

The exact files of the bundle's `sd-card/` directory (`marble_init.bin`, `FUJIMOD.BIN` and the
body's bundle at its card path) become a FAT32 SD card image. The board starts in the reference
mask ROM with the SD boot buttons held (`xp5_install.SD_STARTS`), on Unicorn. The check passes
when strict REC is reached, the resident loader's hook words are in RAM, and after REC the
resident loader has read the bundle from the SD card: every hook word of the bundle holds
the mod's value (the loader writes them last, after it checked the whole file), and REC still
holds. Host reads only between run slices.

    python -m tools.bringup.xp5_sd_boot_v2_release_check xe5-112 BUNDLE OUT
"""
import argparse
import hashlib
import json
from pathlib import Path
import tempfile
import time

from tools import firmware_registry as registry
from tools.bringup import xp5_install
from tools.sd_boot import xe5_mod_bundle, xp5_mods

# Guest time after REC in which the resident loader must have installed the bundle. The staged
# loader (tools/sd_boot/xe5_card_loader_staged) installs from the copy marble_init.bin staged at
# start: the X-E5 1.12 release card reaches REC at 1.37 s and has every hook word in by 3.41 s
# (emulator, 2026-12-29), so 20 s leaves a wide margin.
INSTALL_SECONDS = 20
INSTALL_INSTRUCTIONS = 40_000_000_000


def card_files(sd_card, firmware_id):
    """The SD card's files by card path and the card manifest; the directory must be the bundle's own."""
    sd_card = Path(sd_card)
    record = json.loads((sd_card / 'manifest.json').read_bytes())
    files = {path.relative_to(sd_card).as_posix(): path.read_bytes()
             for path in sorted(sd_card.rglob('*')) if path.is_file() and path.name != 'manifest.json'}
    if any(name.upper().endswith('.DAT') for name in files):
        raise ValueError(f'{sd_card}: an SD boot SD card must not hold an update file')
    bundle = record.get('bundle') or {}
    expected = {**record.get('files', {}), bundle.get('path'): dict(bytes=bundle.get('bytes'),
                                                                     sha256=bundle.get('sha256'))}
    actual = {name: dict(bytes=len(data), sha256=registry.sha256(data)) for name, data in files.items()}
    if (record.get('schema') != xp5_mods.SCHEMA_V2 or record.get('firmware') != firmware_id
            or set(record.get('files', ())) != set(xp5_mods.V2_FILES) or actual != expected):
        raise ValueError(f'{sd_card}: not the SD boot v2 SD card with a bundle of {firmware_id}')
    return files, record


def word_states(read_memory, words):
    states = []
    for address, old, new in words:
        value = int.from_bytes(bytes(read_memory(address, 4)), 'little')
        states.append('mod' if value == new else 'stock' if value == old else hex(value))
    return states


def run(firmware_id, out, *, bundle):
    """Boot `bundle`'s SD card and write `result.json` (and `rec.png`, `installed.png`) into `out`."""
    from fujimod.emulator.media import format_card, write_card_image
    from tools.bringup.emulator_target import APPLICATION_RECIPES
    from tools.bringup.probe_plan import prepare
    from tools.bringup.reference_inputs import firmware_document
    from tools.emulator.prepare.xp5 import Xp5Board

    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    started = time.monotonic()
    files, record = card_files(Path(bundle) / 'sd-card', firmware_id)
    entry = registry.load(firmware_id)
    recipe, start = APPLICATION_RECIPES[firmware_id], xp5_install.SD_STARTS[firmware_id]
    update = xp5_install.registered_update(entry)
    document = firmware_document(entry)
    plan = prepare(firmware_id, None, registry.ROOT / '.tools/corpus/families.sqlite')
    rom = registry.boot_rom_path(registry.load(start.boot_rom))
    loader_words = [(int(row['address'], 16), int(row['old'], 16), int(row['new'], 16))
                    for row in record['mods']['words']]
    packed = xe5_mod_bundle.unpack(files[xe5_mod_bundle.CARD_PATH], firmware_id)
    bundle_words = [(word.site, word.old_word, word.new_word) for word in packed.words]
    result = dict(firmware=firmware_id, overlay=start.overlay, engine=start.engine,
                  boot_rom=dict(firmware=start.boot_rom, body=start.boot_rom_body, sha256=registry.file_sha256(rom)),
                  card={name: dict(bytes=len(data), sha256=registry.sha256(data)) for name, data in files.items()},
                  bundle=dict(load_address=hex(packed.load_address), image_bytes=len(packed.image),
                              image_sha256=hashlib.sha256(packed.image).hexdigest(),
                              words=len(bundle_words), deferred_words=len(packed.deferred)))
    budget = recipe.boot_instructions + start.load_instructions
    with tempfile.TemporaryDirectory(prefix='xp5-sd-boot-v2-release-') as directory:
        card_image = Path(directory) / 'card.img'
        write_card_image(format_card(sorted(files.items())), card_image)
        # One engine from the ROM on: FujiMod refuses the handover to Dynarmic A64 for this start.
        with xp5_install.board_environment(dict(FUJIMOD_XP5_DYNARMIC_A64='0')):
            board = Xp5Board(
                configuration_id=recipe.configuration_id, overlays=(start.overlay,),
                engine=start.engine, quantum=start.quantum, update=update, card_image=card_image,
                boot_rom=rom, execution_policy=start.execution_policy,
                camera_settings=dict(recipe.camera_settings) if recipe.storage_profile else None)
        check = xp5_install.RecCheck(document, plan, recipe.rec_settle_seconds, recipe.rec_system_mode,
                                     loader_words + bundle_words)

        def installed(current):
            return all(state == 'mod' for state in word_states(current.read_memory, bundle_words))

        try:
            outcome = xp5_install.run_until(board, budget, check.settled)
            result.update(rec=dict(outcome=outcome, instructions=board.instructions,
                                   virtual_ticks=board.virtual_ticks, mode_history=check.history),
                          loader_words=word_states(board.read_memory, loader_words))
            frame = check.frame or check.last_frame()
            if frame is not None:
                (out / ('rec.png' if check.frame else 'last.png')).write_bytes(xp5_install._png(frame)[1])
            if outcome == 'stopped':
                deadline = board.virtual_ticks + INSTALL_SECONDS * xp5_install.TICKS_PER_SECOND
                install = xp5_install.run_until(
                    board, INSTALL_INSTRUCTIONS,
                    lambda current: installed(current) or current.virtual_ticks >= deadline)
                # The shooting screen once more, with the mods in: REC must still hold.
                held = check.ready(board, check.state(board))
                result.update(install=dict(outcome=install, instructions=board.instructions,
                                           virtual_ticks=board.virtual_ticks, installed=installed(board),
                                           rec_held=held),
                              loader_words=word_states(board.read_memory, loader_words),
                              bundle_words=word_states(board.read_memory, bundle_words))
                for frame in board.scanout_frames():
                    check.latest[frame['output']] = dict(frame, virtual_ticks=board.virtual_ticks)
                frame = check.last_frame()
                if frame is not None:
                    (out / 'installed.png').write_bytes(xp5_install._png(frame)[1])
            result['failure'] = board.failure
        finally:
            board.close()
    install = result.get('install', {})
    result['reason'] = (
        f'execution failure: {result["failure"]}' if result.get('failure') else
        f'REC not reached within {budget} instructions' if result['rec']['outcome'] != 'stopped' else
        'the resident loader\'s hook words are not in RAM'
        if any(state != 'mod' for state in result['loader_words']) else
        f'the bundle was not installed within {INSTALL_SECONDS} s after REC' if not install.get('installed') else
        'REC did not hold after the bundle was installed' if not install.get('rec_held') else None)
    result.update(passed=result['reason'] is None,
                  seconds=round(time.monotonic() - started))
    (out / 'result.json').write_text(json.dumps(result, indent=2, default=str) + '\n')
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('firmware')
    parser.add_argument('bundle', type=Path, help='a verified FujiMod bundle directory')
    parser.add_argument('out', type=Path)
    args = parser.parse_args(argv)
    result = run(args.firmware, args.out, bundle=args.bundle)
    print(json.dumps({key: result.get(key) for key in ('passed', 'reason', 'rec', 'install', 'seconds')},
                     indent=2, default=str))
    return 0 if result['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
