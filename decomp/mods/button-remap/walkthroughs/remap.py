"""AE-L BUTTON on the FUJIMOD page of an XP5 body: MOVIE REC starts and stops a movie recording from
AE-L, DEFAULT leaves AE-L alone again.

    python -m decomp.tools.mod build --target xs20-330 --mode image --mod button-remap --mod menu-xe5-m1a
    python -m tools.walkthroughs run --target xs20-330 --mods button-remap menu-xe5-m1a \
        --build BUILD_DIR --mode integration --only button-remap/remap --exact --evidence full --out OUT

The setting is chosen through native input and read from the camera; stock's record state shows whether
AE-L reached it as movie record.
"""
from hashlib import sha256
import json
import struct

from decomp.tools import mod
from fujimod.walkthroughs import walkthrough

SETTING = 'FM_buttonRemapAeLock'


def _tap(camera, control, seconds=3):
    camera.set_input(control, 'pressed', edge=True)
    camera.set_input(control, 'released', edge=False)
    camera.settle(seconds * 1_000_000_000)


def _record_state(camera):
    """Stock's movie record state, at the address the body's target names."""
    target = json.loads((mod.MODS / 'targets' / f"{camera.inventory.manifest['target']}.json").read_text())
    return struct.unpack('<I', camera.board.read_memory(int(target['movie_preview_record_state'], 0), 4))[0]


def _shot(camera):
    return sha256(camera.capture().png()).hexdigest()


def _open_settings(camera, guide, row=None):
    """Open FUJIMOD > MOD SETTINGS and return the frame of the menu's FUJIMOD row. Stock reopens the
    menu where it was left, so a second visit that already shows `row` needs no tab navigation."""
    revisit = row is not None
    with guide.step('Open MENU'):
        _tap(camera, 'menu_ok_button')
    if _shot(camera) != row:
        with guide.step('Move to the SHOOTING SETTING tab'):
            _tap(camera, 'focus_stick.left')
            _tap(camera, 'focus_stick.down')
            _tap(camera, 'focus_stick.down')
            _tap(camera, 'focus_stick.right')
        with guide.step('Reach the FUJIMOD row'):
            for control in camera.fujimod_row_controls():
                _tap(camera, control)
        row = _shot(camera)
    with guide.step('Open the FUJIMOD page'):
        _tap(camera, 'focus_stick.right')
        assert _shot(camera) != row, 'RIGHT drew no page over the FUJIMOD row'
    with guide.step('Open MOD SETTINGS'):
        # The page also reopens on the row it was left on.
        if not revisit:
            _tap(camera, 'focus_stick.down')
        page = _shot(camera)
        _tap(camera, 'focus_stick.right')
        assert _shot(camera) != page, 'RIGHT drew no list over the MOD SETTINGS row'
    return row


def _choose(camera, guide, label, move, value):
    with guide.step(f'Choose AE-L BUTTON: {label}'):
        listing = _shot(camera)
        _tap(camera, 'focus_stick.right')
        assert _shot(camera) != listing, 'RIGHT drew no choices over the AE-L BUTTON row'
        _tap(camera, move)
        _tap(camera, 'menu_ok_button')
        assert camera.mod_word(SETTING) == value, f'{label} did not reach the setting'
    with guide.step('Leave the menu'):
        camera.return_to_shooting()
        camera.settle(3_000_000_000)


@walkthrough('AE-L BUTTON: MOVIE REC records from AE-L and DEFAULT does not', feature='button_remap')
def remap(camera, guide):
    with guide.step('Turn the mode dial to P'):
        camera.set_input('mode_dial', 'position', position='P')
    idle = _record_state(camera)
    print('REMAP_IDLE', idle, flush=True)
    row = _open_settings(camera, guide)
    _choose(camera, guide, 'MOVIE REC', 'focus_stick.down', 1)
    with guide.step('Turn the mode dial to Movie'):
        camera.set_input('mode_dial', 'position', position='F')
        camera.settle(3_000_000_000)
    idle = _record_state(camera)
    with guide.step('Press AE-L to start recording'):
        _tap(camera, 'ael_button', 5)
        recording = _record_state(camera)
        print('REMAP_STATES', idle, recording, flush=True)
        assert recording != idle, 'AE-L started no recording'
    with guide.step('Press AE-L to stop recording'):
        _tap(camera, 'ael_button', 8)
        stopped = _record_state(camera)
        print('REMAP_STOPPED', stopped, flush=True)
        assert stopped == idle, 'AE-L did not stop the recording'
    with guide.step('Turn the mode dial back to P'):
        camera.set_input('mode_dial', 'position', position='P')
        camera.settle(3_000_000_000)
    _open_settings(camera, guide, row)
    _choose(camera, guide, 'DEFAULT', 'focus_stick.up', 0)
    with guide.step('Turn the mode dial to Movie'):
        camera.set_input('mode_dial', 'position', position='F')
        camera.settle(3_000_000_000)
    with guide.step('Press AE-L: stock AE-L again'):
        _tap(camera, 'ael_button', 5)
        assert _record_state(camera) == idle, 'DEFAULT still recorded from AE-L'
