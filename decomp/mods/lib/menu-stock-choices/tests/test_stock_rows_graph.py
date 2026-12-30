"""lib/menu-stock-choices on the graph board (../README.md), one boot of the MENU STOCK
CHOICES TEST mod (fixture `stock_camera`, conftest.py): ULTRAFINE (6) on FINE (0) and
ULTRAFINE+RAW (7) on FINE+RAW (2) in IMAGE QUALITY's lists, run in order:

1. the I.Q. popup has 7 rows, ULTRAFINE directly above FINE; the cursor on ULTRAFINE
   applies it with FINE underneath; MENU/OK keeps it and requests the card save; the popup
   reopens on it; ULTRAFINE+RAW (directly above FINE+RAW) then DISP/BACK returns to ULTRAFINE
   and FINE;
2. the AE-L button (IMAGE QUALITY) opens the Fn chooser on ULTRAFINE with 7 rows; DOWN
   applies ULTRAFINE+RAW (FINE+RAW underneath); MENU/OK keeps it;
3. the Q screen's IMAGE QUALITY slot: the front dial steps back to ULTRAFINE and on to RAW,
   a stock row, which clears the extra key.

Throughout, the stored quality is a stock value (0..4), no key outside the stock and extra
keys reaches setp_apply_row, and the library reports no status. Each test writes the trace of
callers that asked for IMAGE QUALITY's shown key while an extra key was current
(callers-*.json); only the declared readers (READERS, stock_rows.c) may get the extra key.
The Q tile and the I.Q. row value read the extra row's record through xpp/value_readers.c.
"""
import json
import struct

import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, cursor, leave_menu, move_to, step, tap
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR, go_to
from decomp.mods.lib.menu.xpp.tests.xt20_menu import QUICK_SCREEN_ID
from decomp.mods.lib.menu.xpp.tests.xt20_menu import turn

pytestmark = pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')

BANK = 0x114c36c                 # settings bank 0
QUALITY_BYTE = 0x11d             # UI_SETP_QUALITY's bank byte
FINE, FINE_RAW, RAW, ULTRA, ULTRA_RAW = 0, 2, 4, 6, 7
IMAGE_TAB, IMAGE_LIST, QUALITY_ROW = 0, 0xea38e4, 1
RECMENU_QUALITY, FN_QUALITY, QUICK_QUALITY_SLOT = 0xec1c60, 0xe7e804, 6   # Q cursor: row 1, column 2
ROWS = 7                         # 5 stock rows + 2
READERS = {0x138afc0, 0x138f4c8,  # stock_rows.c readers: menu_row_info, the list cursor setup
           0x2401b88, 0x23fd43c, 0x23fdd80}  # xpp/value_readers.c: ui_property_value item lookups


def word(camera, name, index=0):
    return camera.word(camera.symbols[name] + 4 * index)


def stored(camera):
    return bytes(camera.board.read_physical(BANK + QUALITY_BYTE, 1))[0]


def mod_value(camera):
    return (word(camera, 'stock_test_enabled'), word(camera, 'stock_test_value'))


def callers(camera, name):
    found = [word(camera, 'xpp_menu_stock_callers', i) for i in range(16)]
    # The mask is linked only once a reader is declared (it is always 0 before).
    answered = word(camera, 'xpp_menu_stock_callers_answered') if 'xpp_menu_stock_callers_answered' in camera.symbols else 0
    trace = [dict(caller=hex(c), answered=bool(answered >> i & 1)) for i, c in enumerate(found) if c]
    (camera.root / f'callers-{name}.json').write_text(json.dumps(trace, indent=1))
    assert {int(t['caller'], 16) for t in trace if t['answered']} <= READERS
    return trace


def no_status(camera):
    assert word(camera, 'stock_test_status') == 0
    assert word(camera, 'xpp_menu_stock_status') == 0
    assert word(camera, 'x70_mod_settings_status') == 0
    assert word(camera, 'xpp_menu_stock_counts', 5) == 0          # no odd key reached stock


def open_quality_popup(camera):
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    go_to(camera, TAB_BAR, IMAGE_TAB)
    step(camera, 'RIGHT')
    go_to(camera, IMAGE_LIST, QUALITY_ROW)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == RECMENU_QUALITY


def test_graph_iq_popup(stock_camera):
    camera = stock_camera
    no_status(camera)
    open_quality_popup(camera)
    assert word(camera, 'xpp_menu_stock_counts', 0) == 3          # three lists built
    assert word(camera, 'xpp_menu_stock_counts', 1) == 6          # two rows each
    assert camera.word(NODE + 0x10) == ROWS
    assert cursor(camera) == 1                                    # opened on FINE
    tap(camera, 'UP')                                             # ULTRAFINE, above FINE
    assert mod_value(camera) == (1, ULTRA) and stored(camera) == FINE
    camera.run(300_000_000)
    camera.save(camera.root / 'iq-ultrafine.png')
    saves = word(camera, 'xpp_menu_stock_counts', 4)
    tap(camera, 'EXE_M')
    camera.run(100_000_000)
    assert word(camera, 'xpp_menu_stock_counts', 4) == saves + 1  # committed: card save requested
    step(camera, 'RIGHT')                                        # reopen the popup
    assert camera.word(NODE) == RECMENU_QUALITY
    callers(camera, 'iq')
    if not READERS:
        pytest.skip('no reader declared yet: trace written to callers-iq.json')
    assert cursor(camera) == 0                                    # the row above FINE
    move_to(camera, 3)                                            # ULTRAFINE+RAW, above FINE+RAW
    assert mod_value(camera) == (1, ULTRA_RAW) and stored(camera) == FINE_RAW
    tap(camera, 'DISP_B')
    camera.run(100_000_000)
    assert mod_value(camera) == (1, ULTRA) and stored(camera) == FINE
    leave_menu(camera)
    no_status(camera)


def test_graph_fn_chooser(stock_camera):
    camera = stock_camera
    camera.press('AE_L')
    assert camera.word(NODE) == FN_QUALITY
    assert camera.word(NODE + 0x10) == ROWS and cursor(camera) == 5
    tap(camera, 'DOWN')
    assert mod_value(camera) == (1, ULTRA_RAW) and stored(camera) == FINE_RAW
    camera.run(300_000_000)
    camera.save(camera.root / 'fn-ultrafine-raw.png')
    tap(camera, 'EXE_M')
    camera.run(300_000_000)
    assert mod_value(camera) == (1, ULTRA_RAW) and stored(camera) == FINE_RAW
    leave_menu(camera)
    no_status(camera)


def test_graph_quick_list(stock_camera):
    camera = stock_camera
    camera.press('K_Q', hold=9_000_000)
    assert camera.word(NODE + 4) == QUICK_SCREEN_ID
    for _ in range(8):
        if cursor(camera) == QUICK_QUALITY_SLOT:
            break
        tap(camera, 'RIGHT' if cursor(camera) % 4 < QUICK_QUALITY_SLOT % 4 else 'DOWN')
    assert cursor(camera) == QUICK_QUALITY_SLOT
    camera.run(300_000_000)
    camera.save(camera.root / 'q-ultrafine-raw.png')
    turn(camera, -1)
    assert mod_value(camera) == (1, ULTRA) and stored(camera) == FINE
    turn(camera, -1)
    assert mod_value(camera)[0] == 0 and stored(camera) == RAW
    assert word(camera, 'xpp_menu_stock_counts', 3) >= 1          # clear() on the stock row
    turn(camera, 1)
    assert mod_value(camera) == (1, ULTRA) and stored(camera) == FINE
    step(camera, 'EXE_M')
    camera.run(300_000_000)
    assert stored(camera) in (FINE, FINE_RAW, RAW, 1, 3)
    no_status(camera)
