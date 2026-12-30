"""lib/settings saves only with every menu closed (X-Processor Pro). The test mod's
set runs for each staged preview and requests a save on a change, as real mods
do; the save must wait while the menu-open flag (menu state block + 0x850) is
set and then hold the committed value. The tests run in order on one camera:
a cancelled SET-UP popup preview, a kept one, and a Q-screen dial step.

The SET-UP menus leave REC (ui_mode), so the popup tests also pass without the
menu flag; the Q screen and the Fn chooser stay in REC, and the Q test fails
without it (control run, 2026-11-05).

The Q slot is marked as the entry's by writing the library's owned mask, the
one guest write besides key input; the assignment through EDIT/SAVE QUICK MENU
is covered by the aspect-ratio test_q_assignment.py. That value list only
assigns the slot: it previews stock rows and never calls an entry's set.
"""
import json

import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, SETUP_TAB, SETUP_LIST, cursor, step, tap, move_to, leave_menu
from decomp.mods.lib.menu.xpp.tests.xt20_menu import turn

pytestmark = pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')

SETTINGS_PATH = 'FUJIMOD/SETTINGS.JSN'
SAVE_TAB, SAVE_ROW, SETUP_ROWS = 0xeb6d80, 5, 5     # SET UP > SAVE DATA SET-UP: 4 stock rows + the entry
QUICK_SCREEN_ID = 2
MENU_OPEN = 0x850
OPEN_WAIT = 400_000_000      # longer than the library's save poll and a card write
OFF, ON = 0, 1


def value(camera):
    return camera.word(camera.symbols['menu_idle_test_value'])


def menu_open(camera):
    return camera.word(NODE + MENU_OPEN) & 0xff


def saved(camera):
    """The saved date_folders value (the emitter leaves out a field at its schema
    default, false), or None while there is no file."""
    try:
        document = bytes(camera.board.native.card_read('sd', SETTINGS_PATH))
    except Exception:   # noqa: BLE001 - no file yet
        return None
    return json.loads(document)['save_data'].get('date_folders', False)


def wait_saved(camera, expected):
    for _ in range(60):
        if saved(camera) == expected:
            return
        camera.run(20_000_000)
    assert saved(camera) == expected


def open_popup(camera):
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    for _ in range(SETUP_TAB):
        step(camera, 'DOWN')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SETUP_LIST
    move_to(camera, SAVE_ROW)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SAVE_TAB and camera.word(NODE + 0x10) == SETUP_ROWS
    move_to(camera, SETUP_ROWS - 1)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == camera.symbols['xpp_menu_setup_options']    # entry 0's popup


def test_a_cancelled_popup_preview_is_never_saved(gate_camera):
    camera = gate_camera
    assert value(camera) == OFF and saved(camera) is None
    open_popup(camera)
    tap(camera, 'DOWN')
    assert value(camera) == ON and menu_open(camera)          # previewed, save requested
    camera.run(OPEN_WAIT)
    assert menu_open(camera) and saved(camera) is None        # held while the popup is open
    tap(camera, 'DISP_B')
    assert value(camera) == OFF                               # restored
    leave_menu(camera)
    assert not menu_open(camera)
    for _ in range(30):
        camera.run(20_000_000)
        assert saved(camera) in (None, False), saved(camera)   # nothing, or the restored OFF


def test_a_kept_popup_value_is_saved_once_the_menu_closes(gate_camera):
    camera = gate_camera
    before = saved(camera)
    open_popup(camera)
    tap(camera, 'DOWN')
    assert value(camera) == ON
    camera.run(OPEN_WAIT)
    assert menu_open(camera) and saved(camera) == before
    tap(camera, 'EXE_M')
    assert value(camera) == ON
    leave_menu(camera)
    wait_saved(camera, True)


def test_a_q_dial_step_is_saved_once_the_q_screen_closes(gate_camera):
    camera = gate_camera
    owned = camera.symbols['xpp_menu_q_owned']
    camera.board.write_physical(owned, (1).to_bytes(4, 'little'))     # slot 1 shows the entry
    try:
        camera.run(300_000_000)
        assert saved(camera) == True
        camera.press('K_Q', hold=9_000_000)
        assert camera.word(NODE + 4) == QUICK_SCREEN_ID and cursor(camera) == 0
        turn(camera, -1)
        if value(camera) == ON:
            turn(camera, 1)                                   # the dial may not wrap
        assert value(camera) == OFF, value(camera)
        camera.run(OPEN_WAIT)
        assert menu_open(camera) and saved(camera) == True
        step(camera, 'EXE_M')
        assert not menu_open(camera)
        wait_saved(camera, False)
    finally:
        camera.board.write_physical(owned, bytes(4))
