"""noise-reduction on the graph board (lib/development/xpp/noise-floor/README.md), one boot (fixture `nr_camera`,
conftest.py), run in order. After each still the test reads the 15 strength words of
nr_unit_block (+0x30..+0x70, not +0x44/+0x5c): the words the still's nr_unit_write copied to
the registers 0xfffab030..0xfffab070 after the mod's entry hook (the descriptor table maps
block offset to register offset one to one, test_xpp_build.py; one write per still, stock
fills the block again before the next). Instruction points on the graph board gave stale
registers for some hits of nr_unit_write, so the test reads the block instead.

1. the NOISE REDUCTION popup lists the 9 stock rows (+4..-4) and -5, -6 below them;
2. a still at -4 (stock): 40 in every word, the hook rewrites nothing;
3. -5 chosen (stored stays 0 = -4): 10 in every word, one block rewritten;
4. -6: 0 in every word;
5. 0 (stock, stored 4) chosen again: 160, the hook is off.

The emulator's development ignores the unit, so no test reads the photograph's pixels.
"""
import struct

import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, cursor, leave_menu, step, tap
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR, go_to

pytestmark = pytest.mark.skipif(available() is not None, reason='needs xt20-211 and Arm GNU 13.2.Rel1')

BANK = 0x114c36c                 # settings bank 0
NR_BYTE = 0x11a                  # UI_SETP_NR's bank byte
IMAGE_TAB, IMAGE_LIST, NR_ROW, RECMENU_NR = 0, 0xea38e4, 11, 0xeb8fb8
NR_BLOCK, UNIT = 0x1a51d84, 0xfffab000
STRENGTH = [UNIT + o for o in range(0x30, 0x74, 4) if o not in (0x44, 0x5c)]


def word(camera, name):
    return camera.word(camera.symbols[name])


def stored(camera):
    return bytes(camera.board.read_physical(BANK + NR_BYTE, 1))[0]


def choose(camera, row):
    """MENU/OK, I.Q., NOISE REDUCTION, the popup row (keys 8..0, then -5, -6), MENU/OK."""
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    go_to(camera, TAB_BAR, IMAGE_TAB)
    step(camera, 'RIGHT')
    go_to(camera, IMAGE_LIST, NR_ROW)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == RECMENU_NR
    rows = camera.word(NODE + 0x10)
    for _ in range(2 * rows):                  # DOWN wraps; a tap can be lost while drawing
        if cursor(camera) == row:
            break
        tap(camera, 'DOWN')
    assert cursor(camera) == row, (cursor(camera), rows)
    tap(camera, 'EXE_M')
    camera.run(100_000_000)
    leave_menu(camera)
    return rows


def still(camera):
    """A still; then nr_unit_block's words +0x30..+0x70 (what the still's nr_unit_write
    copied to the unit, the mod's change included) by unit register."""
    camera.shoot()
    camera.run(200_000_000)
    values = struct.unpack('<17I', bytes(camera.board.read_physical(camera.symbols.get('nr_unit_block', NR_BLOCK) + 0x30, 0x44)))
    return {UNIT + 0x30 + 4 * k: value for k, value in enumerate(values)}


def strengths(written):
    values = {written[r] for r in STRENGTH}
    assert written[UNIT + 0x44] == written[UNIT + 0x5c] == 0xc8966432
    assert len(values) == 1, values
    return values.pop()


def test_graph_popup_lists_minus_5_and_minus_6(nr_camera):
    camera = nr_camera
    assert word(camera, 'nr_xt20_status') == 0
    assert stored(camera) == 4
    assert choose(camera, 8) == 11             # -4: 9 stock rows + 2
    assert stored(camera) == 0 and word(camera, 'nr_xt20_enabled') == 0


def test_graph_minus_4_still_is_stock(nr_camera):
    camera = nr_camera
    assert strengths(still(camera)) == 40
    assert word(camera, 'nr_xt20_writes') == 0 and word(camera, 'nr_xt20_mismatches') == 0


@pytest.mark.parametrize('row, key, value', [(9, 10, 10), (10, 11, 0)])
def test_graph_extra_level_reaches_the_unit(nr_camera, row, key, value):
    camera = nr_camera
    writes = word(camera, 'nr_xt20_writes')
    choose(camera, row)
    assert (word(camera, 'nr_xt20_enabled'), word(camera, 'nr_xt20_value')) == (1, key)
    assert stored(camera) == 0
    assert strengths(still(camera)) == value
    assert word(camera, 'nr_xt20_writes') == writes + 1
    assert word(camera, 'nr_xt20_last') == value and word(camera, 'nr_xt20_mismatches') == 0
    assert stored(camera) == 0


def test_graph_stock_choice_turns_the_hook_off(nr_camera):
    camera = nr_camera
    writes = word(camera, 'nr_xt20_writes')
    choose(camera, 4)                          # 0 (stored 4)
    assert stored(camera) == 4 and word(camera, 'nr_xt20_enabled') == 0
    assert strengths(still(camera)) == 160
    assert word(camera, 'nr_xt20_writes') == writes
