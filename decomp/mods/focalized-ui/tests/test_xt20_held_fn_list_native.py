"""The button whose hold opens its function list chooses nothing there until it is let go.

Holding the rear dial's press to change its function opens the list. A contact lost for
40 ms during that hold used to press the dial in the list and choose a row."""
import pytest

from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import restore
from decomp.mods.focalized_ui.tests.xt20_fn_card import prebuilt_shooting

pytestmark = [
    pytest.mark.slow,
    pytest.mark.focalized_ui_cpu_seconds(75),
    pytest.mark.timeout(120),
]

REAR_PRESS = (0, 13)    # GPIO bank and bit of the rear dial's press
SLOT = 7                # R-DIAL among the Fn buttons
IMAGE_SIZE, IMAGE_QUALITY, RAW = 4, 5, 6
FUNCTION_LIST = 461
TICKS_PER_MS = 48_000


@pytest.fixture
def rear(prebuilt_shooting):
    checkpoint, helper = prebuilt_shooting
    menu = restore(checkpoint)
    board = menu.camera.board
    for bank in helper.BANKS:
        board.write_physical(bank + helper.FUNC_SET + SLOT, bytes([IMAGE_SIZE]))

    def set_press(down):
        board.native.xpp_gpio_input('gpio', *REAR_PRESS, not down)
        board.write_physical(helper.POLL_COUNTER, (8).to_bytes(4, 'little'))

    def wait(milliseconds):
        end = board.virtual_ticks + milliseconds * TICKS_PER_MS
        while board.virtual_ticks < end:
            menu.camera.run(1_000_000)

    def listed():
        return (board.read_physical(menu.symbols['menu_open'], 1)[0] == 1
                and menu.stock()[1] == FUNCTION_LIST)

    def function():
        return board.read_physical(helper.BANKS[0] + helper.FUNC_SET + SLOT, 1)[0]

    set_press(True)
    menu.until(listed)
    wait(1200)
    return menu, set_press, wait, listed, function


def test_a_slipped_contact_chooses_nothing_and_the_next_press_does(rear):
    menu, set_press, wait, listed, function = rear
    for _ in range(2):
        set_press(False)
        wait(40)
        set_press(True)
        wait(800)
        assert listed()
    set_press(False)
    wait(600)
    assert listed() and function() == IMAGE_SIZE

    menu.press('DOWN')    # one row, or two when the hold is long enough to repeat
    wait(300)
    set_press(True)
    wait(150)
    set_press(False)
    menu.until(lambda: not listed())
    wait(500)
    assert function() in (IMAGE_QUALITY, RAW)    # the highlighted row, not the one at opening
