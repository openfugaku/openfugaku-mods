"""X-T3 5.11: SET UP > BUTTON/DIAL SETTING > FUNCTION (Fn) SETTING in the Focal menu shows each button's own
assignment, from power-on and after a button was pressed while shooting, and a value chosen on a row changes only
that button.

Stock reads UI_SETP_FUNC_SET (0x2dc) for the button ui_info_fn_index names (setp_effective_get case 0x01d5a6cc,
setp_apply_row case 0x01d51cb4, both through fn_index_property 0x00ffa314: button 0 is 0x2dc itself, buttons 1 to 15
are 0x2dd to 0x2eb). The getter returns the stored code's row in 0x2dc's conversion table.

`BUTTONS` is the reference: stock's own FUNCTION (Fn) SETTING screen on a stock boot (strict emulator run,
2026-12-22, no mods). On each of its 13 rows MENU/OK opened the row's function list, DOWN and MENU/OK chose another
function; the run recorded stock's cursor row key, ui_info_fn_index (0x018c8590) with the list open, and the bank 0
bytes (0x0181c3a0 on) that differed after the choice: one byte each time. Stock's cursor never stops on key 8.
`python -m tools.sd_boot.xp4_settings_watch record-stock --firmware xt3-511 --out REF.json` runs that screen again
and prints each row.

Before the fix every row showed the value of the button ui_info_fn_index named (Fn1's from power-on).
"""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_fn_rows as fn
from emulator.viewer.xt3_511 import focal_nav as nav

SET_UP = 5
BANK = 0x0181c3a0
# Row key: (ui_info_fn_index, bank 0 offset of the byte changed), in the order of stock's list: Fn1 to Fn6, T-Fn1,
# T-Fn2 to T-Fn4, AE-L, AF-L, R-DIAL.
BUTTONS = {1: (0, 0x19f), 2: (1, 0x1a0), 3: (2, 0x1a1), 4: (3, 0x1a2), 5: (4, 0x1a3), 6: (5, 0x1a4), 7: (6, 0x1a5),
           9: (7, 0x1a6), 10: (8, 0x1a7), 11: (9, 0x1a8), 12: (10, 0x1a9), 13: (11, 0x1aa), 14: (12, 0x1ab)}
# The row whose button was pressed while shooting, and whose value the guide then changes: Fn3.
PRESSED = 3


def _body(camera):
    return fn.FnButtons(property=0x2dc, values=camera.stock_address('setup_func_set_table'),
                        buttons={key: fn.FnButton(index, BANK + offset) for key, (index, offset) in BUTTONS.items()})


def _open(camera):
    nav.open_page(camera)
    nav.rail_to(camera, SET_UP)
    nav.enter_group(camera, 'BUTTON/DIAL SETTING')
    nav.enter_group(camera, 'FUNCTION (Fn) SETTING')


def _close(camera):
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.close_page(camera)


@walkthrough('Read every Fn button row and change one on the X-T3', role='test')
def fn_rows(camera, guide):
    body = _body(camera)
    _open(camera)
    first = fn.check_rows(camera, guide, body, 'From power-on')
    values = {shown for _, shown in first.values()}
    assert len(values) > 1, first  # the buttons' stock defaults differ
    _close(camera)
    fn.set_fn_index(camera, body, PRESSED)
    _open(camera)
    fn.check_shown(camera, guide, body, first, 'After a button press')
    assert fn.fn_index(camera) == body.buttons[PRESSED].index
    label = first[PRESSED][0]
    fn.check_write(camera, guide, body, label, 'Change one button')
    fn.check_no_button_rows(camera, guide, body, 'A row that is no button')
    _close(camera)
