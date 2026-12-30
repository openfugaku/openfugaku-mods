"""X-T3 5.11: MENU STYLE X100VI, the stock menu tree drawn by the shared menu stack (xt3_menu_tree.c).

From the STOCK look, SET UP > FUJIMOD SET-UP > MENU STYLE > X100VI reopens the menu in the X100VI look on
FUJIMOD SET-UP's MENU STYLE row; BACK shows SET UP. I.Q., AF/MF, SHOOTING, FLASH and MOVIE show one SHOOTING MENU, its rows under raised
group rows in section order (IMAGE QUALITY, IMAGE PROCESSING, AF/MF SETTING, SHOOTING SETTING, FLASH SETTING,
MOVIE SETTING). The rail moves through every tab and back: on a SHOOTING MENU tab the same rows move to that
tab's first section, SET UP is a tab of its own and MY MENU follows it. The rows move with the d-pad and a page at a time with
the front dial; a value's picker opens over its row in IMAGE PROCESSING, another option applies and reads
back, and the original option is applied again; a toggle flips and flips back. BACK closes the menu and MENU/OK
opens it again in the X100VI look on its first tab. MENU STYLE > STOCK, under SET UP > FUJIMOD SET-UP,
returns to the STOCK look. Every settled screen has presented each frame it laid out, Focal reports no error, and no key waited in
the runtime's overflow."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav
from emulator.viewer.xt3_511.tree_nav import (
    KIND_GROUP, KIND_VALUE, ROW_LIMIT, TAB_LIMIT, apply_option as _apply_option, apply_record as _apply_record,
    drawn as _drawn, find_row as _find_row, observed as _observed, open_picker as _open_picker, press as _press,
    root_probe as _root, row as _row, settled as _settled, tab as _page, text as _text, to_rows as _to_rows,
    tree_up as _tree_up)

SET_UP = 5                              # the STOCK look's SET UP tab
STOCK, X100VI = 0, 1                    # xt3_menu_style.h FOCALIZED_XT3_STYLE_*
STYLES = ('STOCK', 'X100VI')            # MENU STYLE's choices, in order
STATUS_ENABLED = 0                      # enum FM_MenuStatus
FRONT_DIAL_ROWS = 8                     # input_bindings_xp4_dials.c XT3_FRONT_DIAL_ROWS
PICKER_ROWS = ('COLOR CHROME EFFECT', 'GRAIN EFFECT')  # I.Q. values of three plain options
SHOOTING_MENU = 'SHOOTING MENU'         # the grouped tabs' title (xt3_menu_tree.c xt3_shooting)
MY_MENU = 'MY MENU'                     # the tab after SET UP (xt3_my_menu.c)
SECTIONS = ('IMAGE QUALITY', 'IMAGE PROCESSING', 'AF/MF SETTING', 'SHOOTING SETTING', 'FLASH SETTING',
            'MOVIE SETTING')            # menu-provider-stock/xp4 generate.py SECTIONS
SECTION_SLOTS = 12                      # xt3_menu_tree.c XT3_SECTIONS


def _sections(camera):
    """xt3_menu_tree.c's struct xt3_sections: [(title, tab page)] in order. Its layout: u32 count,
    u16 first[SECTION_SLOTS + 1], then char *title[SECTION_SLOTS] and FM_MenuId page[SECTION_SLOTS]."""
    address = nav.local_int(camera, 'xt3_sections') & 0xffffffff
    assert address, 'the SHOOTING MENU sections are not read'
    count = struct.unpack('<I', camera.read(address, 4))[0]
    titles = 4 + 2 * (SECTION_SLOTS + 1)
    titles += -titles % 4
    pointers = struct.unpack(f'<{SECTION_SLOTS}I', camera.read(address + titles, 4 * SECTION_SLOTS))
    pages = struct.unpack(f'<{SECTION_SLOTS}I', camera.read(address + titles + 4 * SECTION_SLOTS, 4 * SECTION_SLOTS))
    return [(bytes(camera.read(pointers[at], 40)).split(b'\0')[0].decode(), pages[at]) for at in range(count)]


def _headings(observed):
    """The listed group rows: [(listed index, section)], a section by its computed row's handle."""
    count = min(observed.row_count, len(observed.rows))
    return [(index, (observed.rows[index] >> 16) - 1) for index in range(count)
            if _row(observed, index)[0] == KIND_GROUP]


def _section_of(observed, index):
    """The section listed row `index` is under."""
    return max((section for at, section in _headings(observed) if at <= index), default=None)


def _to_tab(camera, page):
    """The rail on the tab of `page` (from the order the rail walk read), then its rows."""
    if not _observed(camera).rail:
        _press(camera, 'left', lambda: _observed(camera).rail == 1, 'the rail')
    want = _order.index(page)
    while _page(camera) != page:
        here = _order.index(_page(camera))
        before = _page(camera)
        _press(camera, 'down' if want > here else 'up', lambda before=before: _page(camera) != before,
               'the next tab')
    _to_rows(camera)


def _to_top(camera):
    """Focus the first row under the first group row."""
    observed = _observed(camera)
    top = next(i for i in range(observed.row_count) if _row(observed, i)[0] != KIND_GROUP)
    while _observed(camera).focused_index > top:
        before = _observed(camera).focused_index
        _press(camera, 'up', lambda before=before: _observed(camera).focused_index != before, 'the row above')


def _choose_style(camera, guide, label):
    """MENU STYLE on the X100VI look: a row of SET UP > FUJIMOD SET-UP."""
    _to_tab(camera, _setup)
    _find_row(camera, lambda observed, index: _text(observed.focused_label) == 'FUJIMOD SET-UP', 'FUJIMOD SET-UP row')
    _press(camera, 'menu_ok', lambda: _observed(camera).depth == 2, 'FUJIMOD SET-UP')
    _find_row(camera, lambda observed, index: _text(observed.focused_label) == 'MENU STYLE', 'MENU STYLE row')
    picker = _open_picker(camera, 'MENU STYLE')
    assert picker.option_count == len(STYLES), picker.option_count
    want = STYLES.index(label)
    while _observed(camera).option_index != want:
        before = _observed(camera).option_index
        _press(camera, 'down' if want > before else 'up',
               lambda before=before: _observed(camera).option_index != before, 'the style')
    with guide.step(f'Choose MENU STYLE > {label}'):
        camera.press('menu_ok', until=lambda: nav.local_int(camera, 'xt3_style') == want,
                     description=f'MENU STYLE {label}')


_order = []                             # the rail's pages, from the first tab
_setup = None                           # SET UP's page


@walkthrough('Use MENU STYLE X100VI on the X-T3', role='test', feature='focalized_ui')
def x100vi_menu(camera, guide):
    global _setup
    _order.clear()
    assert nav.local_int(camera, 'xt3_style') == STOCK

    # STOCK look: SET UP > FUJIMOD SET-UP > MENU STYLE > X100VI.
    nav.open_page(camera)
    nav.rail_to(camera, SET_UP)
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    opened = nav.open_picker(camera, 'MENU STYLE')
    assert opened.choices == len(STYLES), opened.choices
    nav.move_choice(camera, X100VI)
    assert nav.choice_label(camera) == 'X100VI'
    with guide.step('Choose MENU STYLE > X100VI'):
        camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
        _settled(camera, 'the X100VI menu')
    observed = _observed(camera)
    assert nav.local_int(camera, 'xt3_style') == X100VI
    # FUJIMOD SET-UP lays its rows out in its own view: the style is read from its setting.
    assert _text(observed.focused_label) == 'MENU STYLE' and nav.local_int(camera, 'xt3_style') == X100VI, (
        _text(observed.focused_label), nav.local_int(camera, 'xt3_style'))
    assert _text(observed.title) == 'FUJIMOD SET-UP' and observed.depth == 2, (_text(observed.title), observed.depth)
    _press(camera, 'back', lambda: _observed(camera).depth == 1, 'SET UP')

    # The rail: DOWN from SET UP goes on to MY MENU (xt3_my_menu.c), the last tab, then wraps to the first;
    # every tab until SET UP again. A SHOOTING MENU tab shows the same rows, the rail's move landing on that
    # tab's first section.
    _press(camera, 'left', lambda: _observed(camera).rail == 1, 'the rail')
    _setup = _page(camera)
    titles = []
    for _ in range(TAB_LIMIT):
        before = _page(camera)
        _press(camera, 'down', lambda before=before: _page(camera) != before, 'the next tab')
        _order.append(_page(camera))
        titles.append(_text(_observed(camera).title))
        if _page(camera) == _setup:
            with guide.step('Show the SET UP tab'):
                pass
            break
        if titles[-1] == MY_MENU:
            with guide.step('Show the MY MENU tab'):
                pass
            continue
        sections = _sections(camera)
        assert tuple(title for title, _ in sections) == SECTIONS, sections
        first = next(at for at, (_, page) in enumerate(sections) if page == _page(camera))
        observed = _observed(camera)
        headings = _headings(observed)
        assert [section for _, section in headings] == list(range(len(SECTIONS))), headings
        assert observed.focused_index > dict((s, i) for i, s in headings)[first], (headings, observed.focused_index)
        assert _section_of(observed, observed.focused_index) == first, (sections[first], observed.focused_index)
        with guide.step(f'Show the {sections[first][0]} section'):
            pass
    assert len(set(_order)) == len(_order) >= 7 and _order[-1] == _setup, _order
    assert titles == [MY_MENU] + [SHOOTING_MENU] * 5 + ['SET UP'], titles
    _first = _order[1]
    _to_tab(camera, _first)

    # Rows: DOWN, and the front dial a page at a time.
    observed = _observed(camera)
    assert observed.row_count > FRONT_DIAL_ROWS, observed.row_count
    first = observed.focused_index
    _press(camera, 'down', lambda: _observed(camera).focused_index > first, 'the next row')
    with guide.step('Turn the front dial to show the next page of rows'):
        before = _observed(camera).focused_index
        camera.turn_dial('front_command_dial', 1, until=lambda: _observed(camera).focused_index > before + 1,
                         description='the front dial')
        _settled(camera, 'the front dial')
    with guide.step('Turn the front dial back'):
        after = _observed(camera).focused_index
        camera.turn_dial('front_command_dial', -1, until=lambda: _observed(camera).focused_index < after,
                         description='the front dial back')
        _settled(camera, 'the front dial back')
    _to_top(camera)

    # A value's picker: another option applies, then the original again. IMAGE SIZE is left alone: its
    # choice 0 does not read back in any look (XT3 walkthrough failures, lib-menu-stock-choices/image-size-xt3).
    observed = _find_row(camera, lambda o, i: _row(o, i)[:2] == (KIND_VALUE, STATUS_ENABLED) and not _row(o, i)[2]
                         and _text(o.focused_label) in PICKER_ROWS, 'enabled value')
    label = _text(observed.focused_label)
    assert SECTIONS[_section_of(observed, observed.focused_index)] == 'IMAGE PROCESSING', label
    picker = _open_picker(camera, label)
    keys = list(picker.option_keys[:picker.option_count])
    original = keys.index(picker.picker_current) if picker.picker_current in keys else picker.option_index
    other = next((i for i in range(picker.option_count) if i != original and picker.option_allowed[i] & 1), None)
    assert other is not None, (label, keys)
    with guide.step(f'Choose {label} > another option'):
        _apply_option(camera, other, label)
    _open_picker(camera, label)
    with guide.step(f'Choose {label} > its original option'):
        _apply_option(camera, original, label)

    # A toggle flips in place and back.
    _to_tab(camera, _first)
    _to_top(camera)
    found = _find_row(camera, lambda o, i: _row(o, i)[1] == STATUS_ENABLED and _row(o, i)[2], 'toggle')
    label, index = _text(found.focused_label), found.focused_index
    value = found.row_value[index]
    for turn in ('flip', 'restore'):
        applied = _observed(camera).applied_count
        with guide.step(f'Toggle {label} ({turn})'):
            _press(camera, 'menu_ok', lambda applied=applied: _observed(camera).applied_count != applied,
                   f'{label} to toggle')
    assert _observed(camera).row_value[index] == value, (label, value, _observed(camera).row_value[index])

    # BACK closes the menu; MENU/OK opens it again in the X100VI look.
    camera.press('back', until=lambda: nav.state(camera).open_page == 0, description='the menu to close')
    assert camera.menu_open() == 0 and camera.mod_value('FM_FocalHost_inputOverflowCount') == 0
    with guide.step('MENU/OK opens the X100VI menu'):
        camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
        _settled(camera, 'the X100VI menu again')
    assert _page(camera) == _first and _text(_observed(camera).title) == SHOOTING_MENU, (
        _text(_observed(camera).title), _page(camera), _order)

    # MENU STYLE > STOCK, under SET UP, returns to the STOCK look.
    _choose_style(camera, guide, 'STOCK')
    camera.wait_until(lambda: nav.local_int(camera, 'xt3_tree') == 0 and nav.page_open(camera),
                      'the STOCK menu')
    _settled(camera, 'the STOCK menu')
    assert dict(nav.window(camera)).get('MENU STYLE') in (None, 'STOCK')
    nav.close_page(camera)
