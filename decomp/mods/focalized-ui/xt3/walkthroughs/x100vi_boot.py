"""X-T3 5.11: the menu of a camera whose SD card names no MENU STYLE, which opens in the X100VI look.

MENU/OK opens the X100VI look on the SHOOTING MENU. In its IMAGE QUALITY and IMAGE PROCESSING sections every row
edits in place except a screen stock draws itself (PIXEL MAPPING, EDIT/SAVE CUSTOM SETTING), which hands off to
stock's menu: a mod's value row (CLARITY, ASPECT RATIO, FRAMING GUIDELINE, ...) is a value, and each page row (a
mod's page, TONE CURVE) opens as a page of the look, which BACK leaves. A value whose option stock's row draws as a
badge reads as that badge: FILM SIMULATION's PROVIA/STANDARD, IMAGE SIZE's L 3:2 and DYNAMIC RANGE's DR100%. The first such mod value the build lists applies another option and
then its original one in its picker, with the X100VI look still open. A change shows in its row at once, without
the menu reopened: a stock value's picker (COLOR CHROME EFFECT) and LONG EXPOSURE NR, an ON/OFF value OK flips in
place, each read their new value and read the original back. Stock's dependencies gray rows as in its menu: the
row below LONG EXPOSURE NR (LENS MODULATION OPTIMIZER) and the one below FILM SIMULATION (B & W ADJ., which only a
monochrome simulation offers) are listed disabled. BACK closes the menu."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from emulator.viewer.xt3_511 import focal_nav as nav
from tools.focalized_ui.observation import STATUS_DISABLED
from .x100vi_menu import (KIND_VALUE, SECTIONS, X100VI, _apply_option, _drawn, _observed, _open_picker, _press,
                          _row, _section_of, _settled, _text, _to_rows, _tree_up)
from .x100vi_mod_pages import KIND_PAGE, _goto, _leave_page, _open_page

STOCK_SCREENS = ('PIXEL MAPPING', 'EDIT/SAVE CUSTOM SETTING')  # I.Q. rows stock runs itself
MOD_VALUES = ('CLARITY', 'ASPECT RATIO', 'FRAMING GUIDELINE', 'DESQUEEZE', 'COLOR CHROME FX BLUE', 'SURROUND VIEW')
IQ_SECTIONS = SECTIONS.index('AF/MF SETTING')   # the sections before AF/MF SETTING are I.Q.'s
ICON_GLYPHS = 0x10e000                  # focal_xt3_stock_ids.h FOCALIZED_XT3_PLANE_BADGE: stock icons as glyphs
ROW_LIMIT = 60


def _badge(text):
    """The text is one stock badge drawn as a glyph (a value row's held option, MenuRows.c)."""
    return len(text) == 1 and ord(text) >= ICON_GLYPHS


def _iq_rows(camera):
    """(index, label, kind, value) of each I.Q. row, from the first row DOWN to the AF/MF SETTING section; the
    value as drawn, with its pictograms."""
    _to_rows(camera)
    rows = []
    for _ in range(ROW_LIMIT):
        observed = _observed(camera)
        index = observed.focused_index
        if _section_of(observed, index) >= IQ_SECTIONS:
            return rows
        rows.append((index, _text(observed.focused_label), _row(observed, index)[0], _drawn(observed.focused_value)))
        _press(camera, 'down', lambda index=index: _observed(camera).focused_index > index, 'the next row')
    raise AssertionError(f'no AF/MF SETTING section after {rows}')


def _flip(camera, label):
    """OK on the focused ON/OFF row `label` flips it in place; its row shows the other value at once."""
    before = _text(_observed(camera).focused_value)
    applied = _observed(camera).applied_count
    _press(camera, 'menu_ok', lambda: _observed(camera).applied_count != applied, f'{label} to flip')
    after = _text(_observed(camera).focused_value)
    assert after and after != before, f'{label}: the row reads {after!r} after a flip from {before!r}'
    return before


def _follow_changes(camera, guide):
    """Stock values and toggles show a change in their rows at once, and stock's grays are listed. Moves UP from
    the row the mod value left focused."""
    observed = _focus_up(camera, 'COLOR CHROME EFFECT')
    label = _text(observed.focused_label)
    before = _drawn(observed.focused_value)
    picker = _open_picker(camera, label)
    keys = list(picker.option_keys[:picker.option_count])
    original = keys.index(picker.picker_current) if picker.picker_current in keys else picker.option_index
    other = next((i for i in range(picker.option_count) if i != original and picker.option_allowed[i] & 1), None)
    assert other is not None, (label, keys)
    with guide.step(f'Choose {label} > another option'):
        _apply_option(camera, other, label)
    changed = _drawn(_observed(camera).focused_value)
    assert changed and changed != before, f'{label}: the row reads {changed!r} after another option from {before!r}'
    _open_picker(camera, label)
    with guide.step(f'Choose {label} > its original option'):
        _apply_option(camera, original, label)
    assert _drawn(_observed(camera).focused_value) == before, (label, before, _drawn(_observed(camera).focused_value))

    # B & W ADJ. below FILM SIMULATION: stock offers it for a monochrome simulation only.
    observed = _focus_up(camera, 'FILM SIMULATION')
    assert _row(observed, observed.focused_index + 1)[:2] == (KIND_VALUE, STATUS_DISABLED), (
        _row(observed, observed.focused_index + 1), 'the row below FILM SIMULATION')

    observed = _focus_up(camera, 'LONG EXPOSURE NR')
    label = _text(observed.focused_label)
    assert _row(observed, observed.focused_index)[2], f'{label} is not an ON/OFF value'
    # LENS MODULATION OPTIMIZER, below it, is stock's disabled row on the camera's state.
    assert _row(observed, observed.focused_index + 1)[:2] == (KIND_VALUE, STATUS_DISABLED), (
        _row(observed, observed.focused_index + 1), 'the row below LONG EXPOSURE NR')
    with guide.step(f'Flip {label}'):
        value = _flip(camera, label)
    with guide.step(f'Flip {label} back'):
        _flip(camera, label)
    assert _text(_observed(camera).focused_value) == value, (label, value)


def _focus_up(camera, label):
    """Move UP to the row labeled `label`."""
    for _ in range(ROW_LIMIT):
        observed = _observed(camera)
        if _text(observed.focused_label) == label:
            return observed
        index = observed.focused_index
        _press(camera, 'up', lambda index=index: _observed(camera).focused_index < index, 'the row above')
    raise AssertionError(f'no {label} row above')


@card_files({'FUJIMOD/SETTINGS.JSN': b'{}'})
@walkthrough('Open the X100VI menu a camera starts with on the X-T3', role='test', feature='focalized_ui')
def x100vi_boot(camera, guide):
    assert nav.local_int(camera, 'xt3_style') == X100VI
    with guide.step('MENU/OK opens the X100VI menu'):
        camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
        _settled(camera, 'the X100VI menu')

    rows = _iq_rows(camera)
    # A page row is a page of the look unless stock draws its screen itself: each opens in the tree (one level
    # deeper, the look still up) and BACK returns the focus to its row.
    here = _observed(camera).focused_index
    for index, label, kind, _ in rows:
        if kind != KIND_PAGE or label in STOCK_SCREENS:
            continue
        _goto(camera, index)
        with guide.step(f'Open {label}'):
            _open_page(camera, label)
        _leave_page(camera, label, index)
    _goto(camera, here)
    slashed = [(label, value) for _, label, _, value in rows if value.startswith('/')]
    assert not slashed, slashed
    values = {label: value for _, label, _, value in rows}
    # The camera's settings at boot: PROVIA/STANDARD, L 3:2 and DR100% (firmware/xt3/5.11/menu-tree-capture.txt),
    # each drawn as its record's word-1 badge, as stock's rows draw them.
    badges = {label: values[label] for label in ('FILM SIMULATION', 'IMAGE SIZE', 'DYNAMIC RANGE')}
    assert all(_badge(value) for value in badges.values()) and len(set(badges.values())) == 3, badges

    listed = [label for _, label, _, _ in rows if label in MOD_VALUES]
    if listed:
        label = listed[0]
        assert dict((name, kind) for _, name, kind, _ in rows)[label] == KIND_VALUE, (label, rows)
        _focus_up(camera, label)
        picker = _open_picker(camera, label)
        keys = list(picker.option_keys[:picker.option_count])
        original = keys.index(picker.picker_current) if picker.picker_current in keys else picker.option_index
        other = next((i for i in range(picker.option_count) if i != original and picker.option_allowed[i] & 1), None)
        assert other is not None, (label, picker.option_count)
        with guide.step(f'Choose {label} > another option'):
            _apply_option(camera, other, label)
        assert _tree_up(camera), f'{label}: the X100VI look closed'
        _open_picker(camera, label)
        with guide.step(f'Choose {label} > its original option'):
            _apply_option(camera, original, label)
        assert _tree_up(camera), f'{label}: the X100VI look closed'

    _follow_changes(camera, guide)

    camera.press('back', until=lambda: nav.state(camera).open_page == 0, description='the menu to close')
    assert camera.menu_open() == 0 and camera.mod_value('FM_FocalHost_inputOverflowCount') == 0
