"""X-S10 3.11: the Focal menu's rows that share one stock setting show and change their own button.

- SET UP > BUTTON/DIAL SETTING > FUNCTION (Fn) SETTING: every button row shows its own assignment, from power-on and
  after the ISO button was pressed while shooting, and a value chosen on the ISO row changes only the ISO button.
  Stock reads UI_SETP_FUNC_SET (0x42e) for the button ui_info_fn_index (0x01c1bb1b) names: setp_effective_get case
  0x0210dff8 and setp_apply_row case 0x02105c00 load it and map it with 0x0114fd18. The byte is not the row key:
  stock's list (0x01fd5c00, 0x01fdb8d8) stores the key converted through the list table's own conversion table, 0x1d.
  BUTTONS is what stock's own screen does, read in the emulator on a stock boot with no mods (2026-12-22): on stock's
  FUNCTION (Fn) SETTING each row's list was opened and the next function chosen, and exactly one byte of bank 0
  (0x01b60504) changed each time. Row key: ui_info_fn_index with the row open, the byte that changed.
      REC 1: 0, +0x171      ISO 2: 1, +0x172      Q 3: 2, +0x173        Fn 4: 3, +0x174
      T-Fn1 5: 4, +0x175    T-Fn2 6: 5, +0x176    T-Fn3 7: 6, +0x177    T-Fn4 9: 7, +0x178
      AE-L 10: 8, +0x179    AF-ON 11: 9, +0x17a   Fn DIAL 15: 10, +0x17b
  Stock's screen does not list keys 0 and 8 (row state 2: a Bluetooth pairing shortcut and a row captioned
  "__DUMMY__"), and neither does the page (FOCAL_XT3_MENU_FN_LIST_PROPERTY). Each button's shooting-time handler
  writes its index to the byte and runs 0x02085558, so the guide stands in for an ISO press by writing the ISO
  button's index there (the emulator's ISO contact does not reach that handler).
- SET UP > SCREEN SET-UP > LARGE INDICATORS DISP. SETTING: L1 to R4 (row keys 2 to 9) share UI_SETP_INF_SET_LEFT1
  (0x37a); its getter case 0x0210f0ec and applier case 0x021075ac read menu_function_button (0x01c1bb1c) and map it
  with 0x0114fe7c (key k to 0x378 + k). Bank 0 holds them at +0x38a + key.
- LARGE INDICATORS DISP. SETTING > Expo. DISP.: four check boxes, S-SPEED +0x387, APERTURE +0x388,
  Expo. Comp.(Digit) +0x389 and ISO +0x38a of bank 0 (0 shown, 1 hidden). On stock's own screen (stock boots of this
  emulator, 2026-12-22 and 2026-12-23) MENU/OK on a box stores it at once; DISP/BACK then leaves the list and puts
  every box changed in that visit back, and LEFT leaves it with the boxes as they are. The Focal page kept the
  boxes on DISP/BACK, so a wrong press could only be pressed again. DISP. CUSTOM SETTING's boxes are another
  kind: stock's DISP/BACK leaves that list with them changed (same boot). So the target names the list that puts
  them back (FOCAL_XT3_MENU_CHECK_BOX_UNDO_LISTS: the setting 0x374), and `expo_disp_boxes` presses both ways
  out of it and DISP/BACK out of DISP. CUSTOM SETTING.

The value each row shows is stock's stored code converted as the getter converts it (focal_fn_rows.conv_index)."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt3_511 import focal_fn_rows as fn

SET_UP = 'SET UP'
BANK = 0x01b60504
# Row key: (ui_info_fn_index, offset of the store in bank 0), from stock's own screen (see above).
FN_BUTTONS = {1: (0, 0x171), 2: (1, 0x172), 3: (2, 0x173), 4: (3, 0x174), 5: (4, 0x175), 6: (5, 0x176), 7: (6, 0x177),
              9: (7, 0x178), 10: (8, 0x179), 11: (9, 0x17a), 15: (10, 0x17b)}
ISO = 2  # the ISO button's row key
# menu_function_button holds the row key itself for these rows.
LARGE_BUTTONS = {key: fn.FnButton(key, BANK + 0x38a + key) for key in range(2, 10)}
LARGE_VALUES = 0x0153e138  # the table L1 to R4 open
LARGE_PROPERTY = 0x37a
BANK_BYTES = 0x95f8
# Bytes of the bank that move with no key pressed (seen in stock boots of this emulator): not settings.
BANK_NOISE = frozenset((0x1c, 0x3c, 0x40, 0xac, 0xbc, 0xc0, 0x7a7c, 0x7a7d, 0x7a7f))
EXPO_BOXES = {'S-SPEED': 0x387, 'APERTURE': 0x388, 'Expo. Comp.(Digit)': 0x389, 'ISO': 0x38a}


def _fn(camera):
    return fn.FnButtons(property=0x42e, values=fn.stock_address(camera, 'setup_func_set_table'),
                        buttons={key: fn.FnButton(index, BANK + offset) for key, (index, offset) in FN_BUTTONS.items()},
                        unlisted=(0, 8))


def _open(camera, *groups):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    for group in groups:
        nav.enter_group(camera, group)


def _close(camera):
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.close_page(camera)


@walkthrough('Read every Fn button row and change the ISO button on the X-S10', role='test')
def fn_rows(camera, guide):
    body = _fn(camera)
    groups = ('BUTTON/DIAL SETTING', 'FUNCTION (Fn) SETTING')
    _open(camera, *groups)
    first = fn.check_rows(camera, guide, body, 'From power-on')
    assert len({shown for _, shown in first.values()}) > 1, first  # the buttons' stock defaults differ
    _close(camera)
    fn.set_fn_index(camera, body, ISO)
    _open(camera, *groups)
    fn.check_shown(camera, guide, body, first, 'After an ISO press')
    assert fn.fn_index(camera) == body.buttons[ISO].index
    fn.check_write(camera, guide, body, first[ISO][0], 'Change the ISO button')
    fn.check_no_button_rows(camera, guide, body, 'A row that is no button')
    _close(camera)
    assert camera.focal_health().error == 0


@walkthrough('Read every LARGE INDICATORS L1 to R4 row on the X-S10', role='test')
def large_indicator_rows(camera, guide):
    body = fn.FnButtons(property=LARGE_PROPERTY, values=LARGE_VALUES, buttons=LARGE_BUTTONS,
                        slot='menu_function_button')
    _open(camera, 'SCREEN SET-UP', 'LARGE INDICATORS DISP. SETTING')
    rows = fn.check_rows(camera, guide, body, 'From power-on')
    fn.check_write(camera, guide, body, rows[3][0], 'Change L2')
    _close(camera)
    assert camera.focal_health().error == 0


def _bank(camera):
    return bytes(camera.read(BANK, BANK_BYTES))


def _changed(before, after):
    return {hex(at): (before[at], after[at]) for at in range(BANK_BYTES)
            if before[at] != after[at] and at not in BANK_NOISE}


@walkthrough('DISP/BACK puts the Expo. DISP. boxes back and LEFT keeps them on the X-S10', role='test')
def expo_disp_boxes(camera, guide):
    _open(camera, 'SCREEN SET-UP', 'LARGE INDICATORS DISP. SETTING')
    start = _bank(camera)
    changed = lambda: _changed(start, _bank(camera))
    depth = nav.state(camera).depth

    def press_box(label):
        """MENU/OK on the box: its byte takes the other value at once."""
        nav.goto_row(camera, label)
        before = _bank(camera)[EXPO_BOXES[label]]
        camera.press('menu_ok', until=lambda: _bank(camera)[EXPO_BOXES[label]] == before ^ 1,
                     description=f'the box {label} to change')

    def leave(key, wanted):
        camera.press(key, until=lambda: nav.state(camera).depth == depth and changed() == wanted,
                     description=f'{key} to leave Expo. DISP. with {wanted}')

    aperture = {hex(EXPO_BOXES['APERTURE']): (start[EXPO_BOXES['APERTURE']], start[EXPO_BOXES['APERTURE']] ^ 1)}
    speed = {hex(EXPO_BOXES['S-SPEED']): (start[EXPO_BOXES['S-SPEED']], start[EXPO_BOXES['S-SPEED']] ^ 1)}
    # DISP/BACK: every box changed in this visit takes its entry value again.
    nav.enter_group(camera, 'Expo. DISP.')
    press_box('APERTURE')
    press_box('S-SPEED')
    with guide.step('APERTURE and S-SPEED changed'):
        assert changed() == {**aperture, **speed}, changed()
    leave('back', {})
    with guide.step('DISP/BACK puts both boxes back'):
        pass
    # LEFT: the list is left with the box as it is.
    nav.enter_group(camera, 'Expo. DISP.')
    press_box('APERTURE')
    leave('left', aperture)
    with guide.step('LEFT keeps the box changed'):
        pass
    # A box pressed twice is as it was when the list opened; DISP/BACK puts back only the other one.
    nav.enter_group(camera, 'Expo. DISP.')
    assert changed() == aperture, changed()
    press_box('APERTURE')
    press_box('APERTURE')
    press_box('ISO')
    leave('back', aperture)
    with guide.step('DISP/BACK after APERTURE twice and ISO once'):
        pass
    # The boxes as the guide found them.
    nav.enter_group(camera, 'Expo. DISP.')
    press_box('APERTURE')
    leave('left', {})
    # DISP. CUSTOM SETTING is no such list: stock's DISP/BACK leaves it with the boxes changed (its first box,
    # +0x367 1 to 0, on the same stock boot), and so does the page.
    nav.leave_group(camera)
    first = {hex(0x367): (1, 0)}
    for wanted in (first, {}):
        nav.enter_group(camera, 'DISP. CUSTOM SETTING')
        nav.goto_index(camera, 0)
        camera.press('menu_ok', until=lambda: changed() == wanted, description=f'the first box to store {wanted}')
        nav.leave_group(camera)
        with guide.step("DISP/BACK keeps DISP. CUSTOM SETTING's box"):
            assert changed() == wanted, changed()
    _close(camera)
    assert camera.focal_health().error == 0
