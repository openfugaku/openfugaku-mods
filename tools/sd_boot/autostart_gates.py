"""Emulator gates of the X-Processor 4 SD autostart: install, autostart, fallback, baseline, uninstall and rescue boots.

Every boot starts at the boot ROM reset vector (`tools.emulator.prepare.xp4_rom_start`). The declared inputs are the
camera's boot buttons at power-on (`sd_boot_buttons_held`: held, the ROM loads the card; not held, it boots the serial flash),
the SD card's files and the serial-flash image the boot starts from. A run's NOR image for the next boot is the board's
`nor_medium()`. Nothing here reads a program counter to steer the devices.

    python -m tools.sd_boot.autostart_gates GATE... [--work DIR]
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path
from tools import stock_facts

REC_MODE_WORD = 0x103
SLICE = 10_000_000
# The ARM engine every gate board runs on, as tools/verify_sd_boot_v1_xp4_emulator.py pins it. On Dynarmic a stock ROM
# start from the NOR (no card, buttons not held) leaves the boot path inside one long `run` call: CPU0 steps through
# the NOR aperture to an undefined instruction (the X-E4 2.01 at 9,999,619 instructions with these slices, the X-S10
# 3.11 at 287,994), and where it stops depends on the slice length. On Unicorn both reach REC at 80M instructions.
# FujiMod issue: https://github.com/openfugaku/openfugaku-tools/issues/1645. Go back to the default engine (drop this
# pin) once that is fixed and test_a_stock_nor_start_without_a_card_reaches_rec passes on Dynarmic.
CPU_BACKEND = 'unicorn'
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
STATUS = 'FUJIMOD/AUTOSTRT.TXT'
SETTINGS_SETUP = {'setup': 'done', 'language': 'en'}


def ui_mode_address(firmware_id):
    """The UI mode word of `firmware_id`: its mod target's `ui_mode` symbol.

    A hand-written target lists it in `symbols`; a facts-backed target stores its
    located address in `symbol_map` (`facts.mod_symbols.value.symbols.ui_mode`)."""
    from tools import firmware_registry as registry
    from tools.sd_boot import xp4_mods
    target = xp4_mods.load_target(firmware_id)
    if 'ui_mode' in target.get('symbols', {}):
        return int(target['symbols']['ui_mode'], 16)
    symbol_map = target.get('symbol_map')
    if symbol_map:
        path = registry.ROOT / symbol_map
        if path.is_file():
            facts = json.loads(path.read_text()).get('facts', {})
            entry = facts.get('mod_symbols', {}).get('value', {}).get('symbols', {}).get('ui_mode')
            if isinstance(entry, dict) and isinstance(entry.get('address'), int):
                return entry['address']
    from decomp.tools import mod_port
    return mod_port.stock_symbols(target)['ui_mode']


def card_present(profile, entry):
    """The profile with the firmware's declared CARD contact reading present, when it has one.

    Bodies whose updater inputs set `card_contact.source` to `catalog` locate one GPIO predicate
    (the X-E4: port 10 pin 4, active low). The startup levels can leave that pin released. Stock
    then never starts the SD slot, so a settings file on the card is never read. The X-T3 declares
    no such predicate and is unchanged.
    """
    declared = stock_facts.firmware_file(entry, 'updater-emulator.json')
    if not declared.is_file():
        return profile
    contact = json.loads(declared.read_text()).get('card_contact')
    if not isinstance(contact, dict) or contact.get('source') != 'catalog':
        return profile
    from tools.verify_xp4_updater_emulator import card_contact_from_catalog, with_card_contact
    return with_card_contact(profile, card_contact_from_catalog(entry))


def new_board(firmware_id, card, *, buttons_held, storage_image=None, quantum=64, power_inputs=None, medium=None):
    """A board at the ROM reset vector with `card` (a flash-loader or full card directory, or None) in the SD slot.

    `power_inputs` replaces declared power controller register values of this power-on, by register number: the
    boot reason register reads another value when the RTC alarm powered the camera on, not its power switch.
    `medium` is the SD card itself (a `CardMedium` that already holds `card`'s files) instead of a new one formatted
    from them."""
    from emulator.boards.boot_profile import resolve_boot
    from tools import firmware_registry as registry
    from tools.emulator.prepare import xp4_rom_start
    from tools.emulator.prepare.armv7a import RustApplicationBoard
    entry = registry.load(firmware_id)
    profile = resolve_boot(firmware_id, configuration_id=entry.get('configuration_id') or firmware_id)
    # A card in the slot has to read as present. The X-E4 startup word leaves the catalog CARD pin
    # high (active low, so the firmware treats the slot as empty and never mounts it); the updater
    # declaration already names that pin. With no card, the startup word stays as declared.
    if card is not None:
        profile = card_present(profile, entry)
    if card is None or xp4_rom_start.is_flash_loader_card(card):
        options = xp4_rom_start.rom_start_options(firmware_id, card, sd_boot_buttons_held=buttons_held)
    else:
        # A full card: the ROM reads the same two files; its ffboot.bin is the whole RAM image.
        options = xp4_rom_start.rom_start_options(firmware_id, None, sd_boot_buttons_held=False)
        options['rom_boot'].update(card_files=xp4_rom_start.card_files(card), sd_boot_buttons_held=buttons_held)
    if medium is not None:
        options['rom_boot']['card_files'] = []       # they are on `medium`
    if power_inputs:
        options['rom_boot']['power_inputs'] = {**options['rom_boot']['power_inputs'], **power_inputs}
    declared = stock_facts.firmware_file(entry, 'updater-emulator.json')
    if declared.is_file():
        from tools.emulator.prepare.xp4_serial_flash import updater_mapped_read_gate
        states = json.loads(declared.read_text()).get('mapped_read_states')
        if states:
            # States a ROM-start of this body already declared. The shared gate does not list them.
            options['serial_flash']['mapped_read'] = updater_mapped_read_gate(states)
    from emulator.boards.browser_media import _layout
    from emulator.boards.profile import ProfileError
    try:
        _layout(firmware_id)
        has_settings_layout = True
    except ProfileError:
        has_settings_layout = False
    if not has_settings_layout and storage_image is None:
        from tools.sd_boot import autostart_gate_runs, xp4_mods
        storage_bytes = autostart_gate_runs._storage_defines(xp4_mods.load_target(firmware_id))['BYTES']
        if storage_bytes and len(profile.flash_storage) < storage_bytes:
            storage_image = bytes(profile.flash_storage).ljust(storage_bytes, b'\xff')
    board = RustApplicationBoard(
        firmware_profile=profile, storage_profile='profile' if has_settings_layout else None,
        discovery=False, quantum=quantum,
        camera_settings=SETTINGS_SETUP if has_settings_layout else None,
        storage_image=storage_image, cpu_backend=CPU_BACKEND,
        card_media=() if medium is None else [(0, medium)], **options)
    board.ui_mode_address = ui_mode_address(firmware_id)
    board.firmware_id = firmware_id
    board.needs_first_start_dismiss = not has_settings_layout
    return board


def ui_mode(board):
    return struct.unpack('<I', bytes(board.read_memory(board.ui_mode_address, 4)))[0]


def _run_slice(board, instructions):
    """Run one slice, failing on a board failure; then the board's watcher looks (`autostart_message.Watch`)."""
    board.run(instructions)
    if board.failure is not None:
        raise RuntimeError(f'Board failed after {board.instructions} instructions: {board.failure}')
    look = getattr(board, 'after_slice', None)
    if look is not None:
        look(board)


def run_until(board, condition, limit):
    """Run in slices until `condition(board)`; returns the instruction count, or raises on a failure or the limit."""
    while board.instructions < limit:
        _run_slice(board, SLICE)
        if condition(board):
            return board.instructions
    raise TimeoutError(f'Condition not reached in {board.instructions} instructions')


def _dismiss_first_start_to_rec(board, limit):
    """Bodies without a located settings layout boot into the first-start setup screen (`ui_mode` byte 5);
    dismiss it through catalog physical `disp_back_button` presses until REC (`ui_mode` byte 3) settles."""
    def first_start_or_rec(current):
        mode = ui_mode(current) & 0xff
        if mode == 3:
            return True
        frames = current.scanout_frames()
        return mode == 5 and bool(frames) and bool(frames[0].get('state', {}).get('active'))

    run_until(board, first_start_or_rec, limit)
    if (ui_mode(board) & 0xff) != 3:
        if getattr(board, 'firmware_id', None) != 'gfx100s-213':
            raise RuntimeError(f'{getattr(board, "firmware_id", None)}: no first-start dismissal driver')
        from emulator.viewer.gfx100s_213.board import Gfx100sControls
        controls = Gfx100sControls(board)
        for _ in range(4):
            if (ui_mode(board) & 0xff) == 3:
                break
            if board.instructions >= limit:
                raise TimeoutError(f'Condition not reached in {board.instructions} instructions')
            controls.press('disp_back_button', after=100_000_000)
            if board.failure is not None:
                raise RuntimeError(f'Board failed after {board.instructions} instructions: {board.failure}')
        if (ui_mode(board) & 0xff) != 3:
            raise TimeoutError(f'REC not reached after dismissing first-start in {board.instructions} instructions')
        run_for(board, 120_000_000)
        run_until(board, lambda b: bool(b.scanout_frames()) and b.scanout_frames()[0].get('state', {}).get('layers', 0) >= 2,
                  min(limit, board.instructions + 250_000_000))
    return board.instructions


def run_until_rec(board, limit=1_500_000_000):
    if getattr(board, 'needs_first_start_dismiss', False):
        return _dismiss_first_start_to_rec(board, limit)
    return run_until(board, lambda b: ui_mode(b) == REC_MODE_WORD, limit)


def run_for(board, instructions):
    """Run a further `instructions`, failing on a board failure."""
    end = board.instructions + instructions
    while board.instructions < end:
        _run_slice(board, min(SLICE, end - board.instructions))
    return board.instructions


def card_file(board, path):
    try:
        return bytes(board.card_medium(0).read(path))
    except Exception:
        return None


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('gates', nargs='+')
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--card', type=Path, help='boot this finished card as it is (G2, G4, G10); other gates copy it')
    parser.add_argument('--build', type=Path, help='the mod build the card came from')
    parser.add_argument('--firmware', default='xt3-511',
                        help='the body (G1-G5 use the X-T3 production mod set; G6 any body with sd-autostart)')
    arguments = parser.parse_args(argv)
    from tools.sd_boot import autostart_gate_runs
    autostart_gate_runs.FIRMWARE = arguments.firmware
    if arguments.card:
        autostart_gate_runs.EXACT.update(card=arguments.card.resolve(), build=arguments.build.resolve())
    results = {}
    for name in arguments.gates:
        results[name] = getattr(autostart_gate_runs, name.lower())(arguments.work)
        print(json.dumps({name: results[name]}, indent=2), flush=True)
    return 0 if all(r['passed'] for r in results.values()) else 1


if __name__ == '__main__':
    sys.exit(main())
