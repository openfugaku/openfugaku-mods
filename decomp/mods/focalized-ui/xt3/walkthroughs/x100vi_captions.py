"""X-T3 5.11: stock's captions and pictograms in MENU STYLE X100VI read as stock's own menu reads them.

MENU/OK opens the X100VI look on the SHOOTING MENU. A value row draws the badge stock's row draws for the option it
holds. IMAGE SIZE reads its badge (L 3:2) and its picker lists the size and aspect marks for each aspect and the next
size; the guide prints every IMAGE SIZE option's key and whether stock offers it. FILM SIMULATION and WHITE BALANCE
open on their live pickers, whose wheels draw stock's icons, and BACK keeps the simulation and balance they hold.
DYNAMIC RANGE reads its DR100 badge, and its picker DR100 to DR400 badges. Under SHOOTING SETTING, DRIVE SETTING > BKT
SETTING's ISO BKT reads its step's badge, and so do its options. In the MOVIE SETTING section MOVIE MODE reads its size
and frame rate badges, F-Log/HLG RECORDING the icon stock draws for it, and so do its options; AF-C CUSTOM SETTING's
TRACKING SENSITIVITY and AF SPEED read stock's steps (+2 and 0, not the key numbers 2 and 5). Under SET UP, USER
SETTING's language row has a label, SOUND SET-UP's volumes have values and POWER MANAGEMENT's AUTO POWER OFF reads
2 MIN. No stock icon fails to draw. Each screen is shown before its captions are checked; the guide lists every
caption that reads otherwise and fails once all were shown. BACK closes the menu."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from emulator.viewer.xt3_511 import focal_nav as nav
from tools.focalized_ui.observation import OPTION_ALLOWED
from .x100vi_menu import (SECTIONS, X100VI, _drawn, _observed, _open_picker, _press, _section_of, _settled, _text,
                          _to_rows, _tree_up)
from .x100vi_live_values import _open_live, _rail_to
from .x100vi_setup import _back, _enter

ROW_LIMIT = 60                          # rows a search moves through on the SHOOTING MENU
TAB_LIMIT = 10                          # rail entries: FOCALIZED_RAIL_ENTRIES
PICTOGRAMS = (0xe000, 0xf8ff)           # stock's pictograms in its text
ICON_GLYPHS = 0x10e000                  # focal_xt3_stock_ids.h FOCALIZED_XT3_PLANE_BADGE: stock icons as glyphs
ASPECTS = 3                             # IMAGE SIZE: each size at 3:2, 16:9 and 1:1


def _pictograms(text):
    return sum(PICTOGRAMS[0] <= ord(c) <= PICTOGRAMS[1] for c in text)


def _icon(text):
    """The text is one stock icon drawn as a glyph."""
    return len(text) == 1 and ord(text) >= ICON_GLYPHS


def _icons(text):
    """The text is stock icons drawn as glyphs, `len(text)` of them."""
    return bool(text) and all(ord(c) >= ICON_GLYPHS for c in text)


def _icon_failures(camera):
    """xt3_film_icons.c Focalized_xt3IconFailure.count: the stock icons the glyph atlas could not draw."""
    return camera.mod_value('Focalized_xt3IconFailure')


def _wheel(camera, guide, label):
    """Open `label` on its live picker from its row, show the wheel, and leave it with BACK: on the option it
    opened on, BACK writes nothing (MenuLivePicker.c Focalized_MenuLivePicker_back)."""
    observed = _find(camera, label)
    assert observed is not None, f'no {label} row'
    value = _drawn(observed.focused_value)
    depth = observed.depth
    with guide.step(f'Open {label} on the live picker'):
        _open_live(camera, label)
    _press(camera, 'back', lambda: _observed(camera).depth == depth and not _observed(camera).live_picker,
           f'{label}: BACK to the row')
    return value


def _open_page(camera, label):
    """Move DOWN to the row labeled `label` and open its page with OK."""
    observed = _find(camera, label)
    assert observed is not None, f'no {label} row'
    depth = observed.depth
    _press(camera, 'menu_ok', lambda: _observed(camera).depth == depth + 1 and
           _text(_observed(camera).title) == label, f'the {label} page')


def _move(camera, control, until, description):
    """A key that moves the focus: wait for the move to show, not for the screen to settle (each screen a
    step shows settles first)."""
    camera.press(control, until=until, description=description)


def _find(camera, label):
    """Move DOWN from the focused row to the row labeled `label`; None when no row below has it."""
    for _ in range(ROW_LIMIT):
        observed = _observed(camera)
        if _text(observed.focused_label) == label:
            return observed
        before = observed.focused_index
        if before + 1 >= observed.row_count:
            return None
        _move(camera, 'down', lambda before=before: _observed(camera).focused_index != before, 'the next row')
    return None


def _options(camera, label, count):
    """The labels, as drawn, of the open picker's focused option and the next allowed ones below it, `count`
    in all (the picker skips the options stock does not offer); then BACK closes the picker."""
    labels = [_drawn(_observed(camera).option_label)]
    while len(labels) < count:
        observed = _observed(camera)
        here = observed.option_index
        if not any(observed.option_allowed[i] & OPTION_ALLOWED for i in range(here + 1, observed.option_count)):
            break
        _move(camera, 'down', lambda here=here: _observed(camera).option_index != here, f'{label}: the next option')
        labels.append(_drawn(_observed(camera).option_label))
    _press(camera, 'back', lambda: _observed(camera).picker == 0, f'{label}: the picker to close')
    return labels


def _rail_to_section(camera, section):
    """The rail down to the SHOOTING MENU tab whose rows start at `section`, then its rows."""
    if not _observed(camera).rail:
        _press(camera, 'left', lambda: _observed(camera).rail == 1, 'the rail')
    for _ in range(TAB_LIMIT):
        observed = _observed(camera)
        here = _section_of(observed, observed.focused_index)
        if here is not None and SECTIONS[here] == section:
            _to_rows(camera)
            return
        before = observed.tabs[0]
        _move(camera, 'down', lambda before=before: _observed(camera).tabs[0] != before, 'the next tab')
    raise AssertionError(f'no {section} tab on the rail')


@card_files({'FUJIMOD/SETTINGS.JSN': b'{"menu":{"style":"x100vi"}}'})
@walkthrough('Read stock captions in the X100VI look on the X-T3', role='test', feature='focalized_ui')
def x100vi_captions(camera, guide):
    assert nav.local_int(camera, 'xt3_style') == X100VI
    problems = []
    failures = _icon_failures(camera)

    def check(condition, what, shown):
        if not condition:
            problems.append((what, shown))

    with guide.step('MENU/OK opens the X100VI menu'):
        camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
        _settled(camera, 'the X100VI menu')
    _to_rows(camera)

    # IMAGE SIZE: a size mark and an aspect mark, in the row and in each option.
    observed = _find(camera, 'IMAGE SIZE')
    assert observed is not None, 'no IMAGE SIZE row'
    value = _drawn(observed.focused_value)
    check(_icon(value), 'IMAGE SIZE value', value)
    with guide.step('Open IMAGE SIZE'):
        observed = _open_picker(camera, 'IMAGE SIZE')
    # Stock hides the 1.25x crop sizes (keys 12 to 14, menucom_request state 3) unless 1.25x crop mode is on.
    image_size_keys = [observed.option_keys[i] for i in range(observed.option_count)]
    print('IMAGE SIZE options (key, offered):', [(observed.option_keys[i], bool(observed.option_allowed[i] &
          OPTION_ALLOWED)) for i in range(observed.option_count)], flush=True)
    check(image_size_keys == [1, 2, 3, 5, 6, 7, 9, 10, 11], 'IMAGE SIZE keys', image_size_keys)
    labels = _options(camera, 'IMAGE SIZE', ASPECTS + 1)
    check(len(labels) == ASPECTS + 1 and all(_pictograms(text) == 2 for text in labels) and
          len(set(labels)) == len(labels), 'IMAGE SIZE options', labels)

    # FILM SIMULATION and WHITE BALANCE: their rows' badges, and stock's icons on their wheels.
    value = _wheel(camera, guide, 'FILM SIMULATION')
    check(_icon(value), 'FILM SIMULATION value', value)
    value = _wheel(camera, guide, 'WHITE BALANCE')
    check(value == 'AUTO' or _icon(value), 'WHITE BALANCE value', value)   # AUTO has no badge

    # DYNAMIC RANGE: the DR badge in the row, and the DR badge alone in each option (no repeated percentage).
    observed = _find(camera, 'DYNAMIC RANGE')
    assert observed is not None, 'no DYNAMIC RANGE row'
    value = _drawn(observed.focused_value)
    check(_icon(value), 'DYNAMIC RANGE value', value)
    with guide.step('Open DYNAMIC RANGE'):
        _open_picker(camera, 'DYNAMIC RANGE')
    # DR200 and DR400 are offered only from higher ISO settings: the picker reads the ones it offers.
    labels = _options(camera, 'DYNAMIC RANGE', 3)
    check(labels == ['\uf065', '\uf066', '\uf067'][:len(labels)] and
          all(_pictograms(text) == 1 for text in labels), 'DYNAMIC RANGE options', labels)

    # SHOOTING SETTING > DRIVE SETTING > BKT SETTING: ISO BKT's steps are stock's icons.
    _rail_to_section(camera, 'SHOOTING SETTING')
    _open_page(camera, 'DRIVE SETTING')
    _open_page(camera, 'BKT SETTING')
    observed = _find(camera, 'ISO BKT')
    assert observed is not None, 'no ISO BKT row'
    value = _drawn(observed.focused_value)
    check(_icon(value), 'ISO BKT value', value)
    with guide.step('Open ISO BKT'):
        _open_picker(camera, 'ISO BKT')
    labels = _options(camera, 'ISO BKT', 3)
    check(len(labels) == 3 and all(_icon(text) for text in labels) and len(set(labels)) == 3, 'ISO BKT options',
          labels)
    _back(camera)
    _back(camera)

    # MOVIE SETTING: MOVIE MODE's size and frame rate badges; F-Log/HLG RECORDING is drawn by stock's icons.
    _rail_to_section(camera, 'MOVIE SETTING')
    with guide.step('Show the MOVIE SETTING section'):
        _settled(camera, 'MOVIE SETTING')
    observed = _find(camera, 'MOVIE MODE')
    value = _drawn(observed.focused_value) if observed is not None else ''
    check(len(value) == 2 and _icons(value), 'MOVIE MODE value', value)
    observed = _find(camera, 'F-Log/HLG RECORDING')
    assert observed is not None, 'no F-Log/HLG RECORDING row'
    value = _drawn(observed.focused_value)
    check(_icon(value), 'F-Log/HLG RECORDING value', value)
    with guide.step('Open F-Log/HLG RECORDING'):
        _open_picker(camera, 'F-Log/HLG RECORDING')
    labels = _options(camera, 'F-Log/HLG RECORDING', 3)
    check(labels and all(_icon(text) for text in labels), 'F-Log/HLG RECORDING options', labels)

    # AF-C CUSTOM SETTING: stock's steps, from +4 (+5) down to 0 (-5).
    assert _find(camera, 'AF-C CUSTOM SETTING') is not None, 'no AF-C CUSTOM SETTING row'
    depth = _observed(camera).depth
    with guide.step('Open AF-C CUSTOM SETTING'):
        _press(camera, 'menu_ok', lambda: _observed(camera).depth == depth + 1, 'the AF-C CUSTOM SETTING page')
    values = {}
    for label in ('TRACKING SENSITIVITY', 'AF SPEED'):
        observed = _find(camera, label)
        values[label] = _drawn(observed.focused_value) if observed is not None else None
    check(values == {'TRACKING SENSITIVITY': '+2', 'AF SPEED': '0'}, 'AF-C CUSTOM SETTING values', values)
    _back(camera)

    # SET UP: the language row's label, the volumes and AUTO POWER OFF.
    _rail_to(camera, 'SET UP')
    _enter(camera, 'USER SETTING')
    with guide.step('Open USER SETTING'):
        _settled(camera, 'USER SETTING')
    check(_find(camera, '/LANG.') is not None, 'USER SETTING language row', _drawn(_observed(camera).focused_label))
    _back(camera)
    _enter(camera, 'SOUND SET-UP')
    with guide.step('Open SOUND SET-UP'):
        _settled(camera, 'SOUND SET-UP')
    observed = _find(camera, 'AF BEEP VOL.')
    value = _drawn(observed.focused_value) if observed is not None else ''
    check(_pictograms(value) == 1 or _icon(value), 'AF BEEP VOL. value', value)
    _back(camera)
    _enter(camera, 'POWER MANAGEMENT')
    with guide.step('Open POWER MANAGEMENT'):
        _settled(camera, 'POWER MANAGEMENT')
    observed = _find(camera, 'AUTO POWER OFF')
    value = _drawn(observed.focused_value) if observed is not None else ''
    check(value == '2 MIN', 'AUTO POWER OFF value', value)
    _back(camera)

    check(_icon_failures(camera) == failures, 'stock icons the atlas could not draw',
          (_icon_failures(camera) - failures, hex(camera.mod_value('Focalized_xt3IconFailure', 8) >> 32)))
    camera.press('back', until=lambda: nav.state(camera).open_page == 0, description='the menu to close')
    assert camera.menu_open() == 0 and camera.mod_value('FM_FocalHost_inputOverflowCount') == 0
    assert not problems, problems
