"""X-S10 3.11: DISP/BACK in the WHITE BALANCE list keeps the mode under the cursor, as stock does.

The Focal page hands WHITE BALANCE to stock's own list, in the still menu and in the movie menu
(FOCAL_XT3_MENU_WB_PROPERTY, FOCAL_XT3_MENU_WB_MOVIE_PROPERTY). Stock's list stores the mode under the cursor the
moment the cursor moves, and it offers no cancel: its foot line reads SET and SHIFT, and DISP/BACK, MENU/OK
(through WB SHIFT) and a half press all leave with that mode in use. The way back to the first mode is to move
the cursor back. So DISP/BACK is no cancel here with or without FujiMod (seen on the emulated camera; not yet
read on a real one).

The guides hold what stock's own lists left in the settings bank on a stock boot (no mods, the same emulator,
2026-12-23; the bank read before and after each key), not a value this code's mapping gives:
- still list at mode dial P, +0x289: opened on AUTO (0); one DOWN, to AUTO AMBIENCE PRIORITY, stored 2 at once;
  DISP/BACK went to stock's page and left 2, also 2 s later and on the shooting screen; in the list again one UP
  stored 0 and DISP/BACK left 0;
- the movie menu's list at the movie position, +0x28a: the same values.
So a change that made DISP/BACK put the first mode back, in Focal or in the hand-off, fails here. The other lists
that apply the row under the cursor are in menu.py (FILM SIMULATION keeps; the colour chrome lists and FILTER
SETTING put the first choice back, as stock's do)."""
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import movie_recording_inputs

from emulator.viewer.xs10_311 import focal_nav as nav

from . import _handoff as handoff

IMAGE_QUALITY = 'IMAGE QUALITY SETTING'
BANK = 0x01b60504                                # stock's live settings bank
WHITE_BALANCE, WHITE_BALANCE_MOVIE = BANK + 0x289, BANK + 0x28a
UI_SETP_WB, UI_SETP_WB_MOVIE = 0x3c5, 0x3c6      # the settings of stock's two WHITE BALANCE lists
STOCK_WB = (0, 2)                                # AUTO, and the row below it: what stock's list stored


def _stock_setting(camera):
    """The setting of stock's open menu table (header: u16 index, u8 kind, u8 flags, u16 property), or None."""
    table = camera.u32(camera.catalog.data['observation']['menu_node'])
    return struct.unpack('<H', camera.read(table + 4, 2))[0] if table else None


def _back_keeps(camera, guide, where, address, setting):
    byte = lambda: camera.read(address, 1)[0]
    stock_list = lambda: not nav.page_open(camera) and camera.menu_open() and _stock_setting(camera) == setting

    def open_list():
        nav.open_page(camera)
        nav.rail_to(camera, nav.tab_index(camera, IMAGE_QUALITY))
        nav.goto_row(camera, 'WHITE BALANCE')
        camera.press('menu_ok', until=stock_list, description="stock's WHITE BALANCE list")

    open_list()
    assert byte() == STOCK_WB[0], (where, byte(), STOCK_WB)
    camera.press('down', until=lambda: byte() != STOCK_WB[0], description='the next mode to be stored')
    with guide.step(f'{where}: DOWN in the list stores the mode under the cursor'):
        pass
    assert byte() == STOCK_WB[1], (where, byte(), STOCK_WB)
    camera.press('back', until=lambda: not stock_list(), description="DISP/BACK out of stock's list")
    with guide.step(f'{where}: DISP/BACK keeps that mode, as stock does'):
        pass
    assert byte() == STOCK_WB[1], (where, byte(), STOCK_WB)
    handoff.leave_stock(camera)
    assert byte() == STOCK_WB[1], (where, byte(), STOCK_WB)
    # The guide ends on the mode it started on, the way stock offers: the list, UP, DISP/BACK.
    open_list()
    camera.press('up', until=lambda: byte() != STOCK_WB[1], description='the first mode to be stored')
    camera.press('back', until=lambda: not stock_list(), description="DISP/BACK out of stock's list")
    handoff.leave_stock(camera)
    with guide.step(f'{where}: UP and DISP/BACK store the first mode again'):
        pass
    assert byte() == STOCK_WB[0], (where, byte(), STOCK_WB)
    assert camera.focal_health().error == 0, camera.focal_health()


@walkthrough("DISP/BACK in stock's WHITE BALANCE list keeps the mode on the X-S10", role='test')
def back(camera, guide):
    # At AUTO stock dims WHITE BALANCE; P is a still position where it is set.
    camera.set_mode_dial('P')
    _back_keeps(camera, guide, 'P', WHITE_BALANCE, UI_SETP_WB)


@movie_recording_inputs
@walkthrough("DISP/BACK in stock's movie WHITE BALANCE list keeps the mode on the X-S10", role='test')
def back_movie(camera, guide):
    camera.set_mode_dial('F')
    _back_keeps(camera, guide, 'Movie', WHITE_BALANCE_MOVIE, UI_SETP_WB_MOVIE)
