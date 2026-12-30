"""MENU/OK on the shooting display behaves as on a stock camera: a press opens
the menu when it is released, and a hold of 2.7 s locks the controls instead
(stock's timer 15, UI_EVT_TO_KEY_LOCK), with stock's yellow lock alert, and
another hold unlocks them.

Stock X70 1.10 in the emulator: the menu does not open while MENU/OK is held,
and the lock alert shows between 2.5 and 3 s into the hold.
"""
import io

import pytest
from PIL import Image

from decomp.mods.lib.tests import modtest
from emulator.viewer.x70_110.walkthrough import X70Camera
from tools.walkthroughs.inventory import Inventory

TICKS_PER_SECOND = 12_000_000
LCD_SELECTOR = 0xc6431c  # LCD instance = 1 - selector
OPEN = 2                 # FOCALIZED_SESSION_OPEN
# UI_SETP_KEY_LOCK: byte 0x1d2 of the active profile image g_00c9bef0;
# the hold changes it.
KEY_LOCK = 0x1d2
# The body of the alert's padlock, beside its keyhole, above the screen's middle.
PADLOCK = (328, 240)


def camera_at_rec(tmp_path):
    inventory = Inventory(modtest.shared('x70-release'))
    return X70Camera(inventory, tmp_path / 'boot', catalog=inventory.camera_catalog)


def run_for(camera, seconds, description):
    until = camera.board.virtual_ticks + int(seconds * TICKS_PER_SECOND)
    camera.wait_until(lambda: camera.board.virtual_ticks >= until, description,
                      seconds=seconds + 1, until_tick=until, track_frames=False)


def lcd(board):
    selector = int.from_bytes(board.read_memory(LCD_SELECTOR, 4, 0), 'little')
    frame = board.scanout(1 - selector if selector in (0, 1) else 0, png=True)
    return Image.open(io.BytesIO(frame.png)).convert('RGB').resize((720, 480))


def yellow(pixel):
    r, g, b = pixel
    return r > 180 and g > 140 and b < 90


def key_lock(camera):
    return camera.board.read_memory(camera.symbols['g_00c9bef0'] + KEY_LOCK, 1, 0)[0]


@pytest.mark.timeout(600)
def test_menu_opens_when_released(tmp_path):
    camera = camera_at_rec(tmp_path)
    try:
        unlocked = key_lock(camera)
        control = camera._key_control('menu')
        camera.set_input(control, 'pressed', edge=None)
        run_for(camera, 0.5, 'MENU/OK held')
        assert camera.word('Focalized_sessionPhase') != OPEN
        camera.set_input(control, 'released', edge=None)
        camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == OPEN,
                          'Focalized UI menu open', seconds=3, track_frames=False)
        assert key_lock(camera) == unlocked
    finally:
        camera.board.close()


@pytest.mark.timeout(600)
def test_menu_hold_locks_and_unlocks_the_controls(tmp_path):
    camera = camera_at_rec(tmp_path)
    try:
        unlocked = key_lock(camera)
        control = camera._key_control('menu')
        camera.set_input(control, 'pressed', edge=None)
        camera.wait_until(lambda: key_lock(camera) != unlocked, 'the control lock', seconds=4,
                          track_frames=False)
        run_for(camera, 1, 'the lock alert')
        assert yellow(lcd(camera.board).getpixel(PADLOCK))
        camera.set_input(control, 'released', edge=None)
        run_for(camera, 1, 'MENU/OK released after the hold')
        assert camera.word('Focalized_sessionPhase') != OPEN
        assert key_lock(camera) != unlocked
        # Another hold unlocks them (stock shows the padlock with OFF).
        camera.set_input(control, 'pressed', edge=None)
        camera.wait_until(lambda: key_lock(camera) == unlocked, 'the controls unlocked', seconds=4,
                          track_frames=False)
        camera.set_input(control, 'released', edge=None)
        run_for(camera, 1, 'MENU/OK released after the second hold')
        assert camera.word('Focalized_sessionPhase') != OPEN
    finally:
        camera.board.close()
