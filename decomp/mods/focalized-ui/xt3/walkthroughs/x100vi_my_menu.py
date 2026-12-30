"""X-T3 5.11: MY MENU in the X100VI look, lib/my-menu's page where stock lists its MY MENU tab (xt3_my_menu.c).

From the STOCK look, MENU STYLE > X100VI opens the X100VI look; MY MENU is on the rail after SET UP, where stock lists its tab. ADD ITEMS
adds IMAGE SIZE and IMAGE QUALITY, the first rows of its first category (stock rows), and MENU STYLE from SET UP >
FUJIMOD SET-UP (a mod's row); MY MENU lists the three in that order under the PINNED section the first pin adds,
and ADD ITEMS counts them with it. EDIT MY MENU moves
IMAGE SIZE down one place, and ADD ITEMS removes IMAGE QUALITY again. The menu closes and opens again in the X100VI
look: MY MENU lists IMAGE SIZE and MENU STYLE, and FUJIMOD/MYMENU.JSN on the SD card names them (a stock row by
its table and key, the mod's row by its declared path). MENU STYLE > STOCK returns to the STOCK look. Every
settled screen has presented each frame it laid out, Focal reports no error, and no key waited in the runtime's
overflow.

x100vi_my_menu_pin_key pins with AE-L, MY MENU's pin button; the X-T3 adapter does not drive its ADC channel."""
import json

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

from .x100vi_live_values import SETUP_TITLE, SHOOTING_MENU, _choose_live_style, _depth, _rail_to
from .x100vi_menu import STOCK, X100VI, SET_UP, _observed, _press, _root, _settled, _text, _tree_up
from .x100vi_setup import _enter, _focus

MY_MENU = 'MY MENU'
ADD_ITEMS, EDIT_MY_MENU = 'ADD ITEMS', 'EDIT MY MENU'
FIRST, SECOND, MOD_ROW = 'IMAGE SIZE', 'IMAGE QUALITY', 'MENU STYLE'
MOD_REFERENCE = 'mod:xt3_menu_style'
PAGE_LIMIT = 40                         # rows a page lists at most here
SAVE_LIMIT = 40_000_000_000             # instructions the settings task may take to write MYMENU.JSN
DOCUMENTS = ('FUJIMOD/MYMENU.JSN', 'MYMENU.JSN')
PINNED, REMOVED = 'PINNED TO', 'REMOVED FROM'


def _open_x100vi(camera, guide):
    """STOCK look: SET UP > FUJIMOD SET-UP > MENU STYLE > X100VI, then BACK to SET UP."""
    assert nav.local_int(camera, 'xt3_style') == STOCK
    nav.open_page(camera)
    nav.rail_to(camera, SET_UP)
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    nav.open_picker(camera, 'MENU STYLE')
    nav.move_choice(camera, X100VI)
    with guide.step('Choose MENU STYLE > X100VI'):
        try:
            camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
        except TimeoutError as error:
            raise AssertionError(f'{error}; root {_root(camera)}; status {camera.focal_status()}') from None
        _settled(camera, 'the X100VI menu')
    _press(camera, 'back', lambda: _depth(camera) == 1, 'SET UP')


def _step(camera, direction):
    """Move MY MENU's focus one row; False when it does not move (the end of the list)."""
    before = _observed(camera).focused_index
    try:
        _press(camera, direction, lambda: _observed(camera).focused_index != before, f'the row {direction}')
    except TimeoutError:
        return False
    return True


def _seek(camera, label):
    """Focus MY MENU's row labeled `label`, looking down from the focused row, then up."""
    seen = []
    for direction in ('down', 'up'):
        for _ in range(PAGE_LIMIT):
            seen.append(_text(_observed(camera).focused_label))
            if seen[-1] == label:
                return
            if not _step(camera, direction):
                break
    raise AssertionError(f'no {label} row on {_text(_observed(camera).title)}: {seen}')


def _count(camera):
    """MY MENU's items, as its ADD ITEMS row counts them ("n/27")."""
    _seek(camera, ADD_ITEMS)
    return int(_text(_observed(camera).focused_value).split('/')[0])


def _items(camera):
    """The labels of MY MENU's pinned rows, in order: the rows between its profile row and EDIT MY MENU."""
    labels = []
    _seek(camera, 'MY MENU PROFILE')
    for _ in range(PAGE_LIMIT):
        before = _observed(camera).focused_index
        _press(camera, 'down', lambda before=before: _observed(camera).focused_index != before, 'the next row')
        label = _text(_observed(camera).focused_label)
        if label == EDIT_MY_MENU:
            return labels
        labels.append(label)
    raise AssertionError(f'MY MENU lists more than {PAGE_LIMIT} rows')


def _my_menu(camera):
    _rail_to(camera, MY_MENU)


def _open(camera, label, title):
    """OK on MY MENU's row `label` opens its page, titled from `title` on."""
    _seek(camera, label)
    observed = _observed(camera)
    depth, applied = observed.depth, observed.applied_count
    try:
        _press(camera, 'menu_ok',
               lambda: _depth(camera) == depth + 1 and _text(_observed(camera).title).startswith(title),
               f'the {label} page')
    except TimeoutError as error:
        observed = _observed(camera)
        raise AssertionError(
            f'{error}; depth {observed.depth} (was {depth}), title {_text(observed.title)!r}, focused '
            f'{_text(observed.focused_label)!r} {observed.focused:#x}, applied {observed.applied_count} (was '
            f'{applied}) node {observed.applied_node:#x} action {observed.applied_action:#x}, stack '
            f'{[hex(node) for node in observed.stack[:observed.depth]]}') from None


def _add_row_to(camera, index):
    """Focus ADD ITEMS's row `index`."""
    while _observed(camera).focused_index != index:
        before = _observed(camera).focused_index
        _press(camera, 'down' if index > before else 'up',
               lambda before=before: _observed(camera).focused_index != before, 'the row')


def _add_row_with(camera, node, description):
    """Focus ADD ITEMS's row of menu node `node`."""
    observed = _observed(camera)
    rows = list(observed.rows[:observed.row_count])
    assert node in rows, (description, hex(node), [hex(row) for row in rows])
    _add_row_to(camera, rows.index(node))


def _toggle(camera, guide, step, result, label):
    """OK on ADD ITEMS's focused row pins or removes it: the title's feedback says which and names the row."""
    feedback = f'{result} '
    with guide.step(step):
        _press(camera, 'menu_ok', lambda: feedback in (title := _text(_observed(camera).title)) and
               title.endswith(f': {label}'), step)


def _document(camera):
    """MYMENU.JSN as the SD card holds it, or None while it is not written."""
    for path in DOCUMENTS:
        try:
            return json.loads(camera.card_file(path))
        except Exception:
            continue
    return None


@walkthrough('Use MY MENU in the X100VI look on the X-T3', role='test', feature='focalized_ui')
def x100vi_my_menu(camera, guide):
    _open_x100vi(camera, guide)

    # FUJIMOD SET-UP and its MENU STYLE row, as the menu names them.
    _focus(camera, 'FUJIMOD SET-UP')
    setup_page = _observed(camera).focused
    _enter(camera, 'FUJIMOD SET-UP')
    _focus(camera, MOD_ROW)
    style_row = _observed(camera).focused
    _press(camera, 'back', lambda: _depth(camera) == 1, 'SET UP')

    with guide.step('Show MY MENU'):
        _my_menu(camera)
    base = _count(camera)
    assert len(_items(camera)) == base, base

    # ADD ITEMS: two stock rows of the first category, then MENU STYLE under SET UP > FUJIMOD SET-UP.
    _open(camera, ADD_ITEMS, ADD_ITEMS)
    _add_row_to(camera, 0)
    _toggle(camera, guide, f'Add {FIRST}', PINNED, FIRST)
    _add_row_to(camera, 1)
    _toggle(camera, guide, f'Add {SECOND}', PINNED, SECOND)
    before = _observed(camera).rows[0]
    _press(camera, 'left', lambda: _observed(camera).rows[0] != before, 'the SET UP category')
    _add_row_with(camera, setup_page, 'FUJIMOD SET-UP')
    _press(camera, 'menu_ok', lambda: style_row in list(_observed(camera).rows[:_observed(camera).row_count]),
           'FUJIMOD SET-UP in ADD ITEMS')
    _add_row_with(camera, style_row, MOD_ROW)
    _toggle(camera, guide, f'Add {MOD_ROW}', PINNED, MOD_ROW)
    _press(camera, 'back', lambda: setup_page in list(_observed(camera).rows[:_observed(camera).row_count]),
           'the SET UP category')
    _press(camera, 'back', lambda: _depth(camera) == 1, MY_MENU)
    total = base + 3
    assert _count(camera) == total, (_count(camera), base)
    items = _items(camera)
    assert items[-3:] == [FIRST, SECOND, MOD_ROW], items

    # EDIT MY MENU also lists the PINNED section the first pin adds, and NEW SECTION
    # at the end: IMAGE SIZE moves down one place.
    _open(camera, EDIT_MY_MENU, EDIT_MY_MENU)
    first = _observed(camera).row_count - 4
    _add_row_to(camera, first)
    with guide.step(f'Move {FIRST} down one place'):
        _press(camera, 'menu_ok', lambda: True, f'{FIRST} to move')
        _press(camera, 'down', lambda: _observed(camera).focused_index == first + 1, f'{FIRST} one place down')
        _press(camera, 'menu_ok', lambda: True, f'{FIRST} to drop')
    _press(camera, 'back', lambda: _depth(camera) == 1, MY_MENU)
    assert _items(camera)[-3:] == [SECOND, FIRST, MOD_ROW], _items(camera)

    # ADD ITEMS removes IMAGE QUALITY again.
    _open(camera, ADD_ITEMS, ADD_ITEMS)
    _add_row_to(camera, 1)
    _toggle(camera, guide, f'Remove {SECOND}', REMOVED, SECOND)
    _press(camera, 'back', lambda: _depth(camera) == 1, MY_MENU)
    assert _count(camera) == total - 1, (_count(camera), total)

    # Close and open again: MY MENU keeps its items and order; MYMENU.JSN names them.
    camera.press('back', until=lambda: nav.state(camera).open_page == 0, description='the menu to close')
    with guide.step('MENU/OK opens the X100VI menu again'):
        camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
        _settled(camera, 'the X100VI menu again')
    with guide.step('MY MENU keeps its items'):
        _my_menu(camera)
        assert _count(camera) == total - 1, (_count(camera), total)
        assert _items(camera)[-2:] == [FIRST, MOD_ROW], _items(camera)
    camera.wait_until(lambda: (document := _document(camera)) is not None and MOD_REFERENCE in json.dumps(document),
                      'MYMENU.JSN on the SD card', instruction_limit=SAVE_LIMIT)
    text = json.dumps(_document(camera))
    assert 'stock:t' in text and text.rindex('stock:t') < text.index(MOD_REFERENCE), text

    # MENU STYLE > STOCK.
    _rail_to(camera, SETUP_TITLE)
    _enter(camera, 'FUJIMOD SET-UP')
    _choose_live_style(camera, guide)


@walkthrough('Pin a row to MY MENU with AE-L in the X100VI look on the X-T3', role='test', feature='focalized_ui')
def x100vi_my_menu_pin_key(camera, guide):
    _open_x100vi(camera, guide)
    _my_menu(camera)
    base = _count(camera)
    _rail_to(camera, SHOOTING_MENU)
    _focus(camera, 'GRAIN EFFECT')
    with guide.step('Pin GRAIN EFFECT with AE-L'):
        camera.press('ae_lock', until=False, description='AE-L on GRAIN EFFECT')
        _settled(camera, 'GRAIN EFFECT pinned')
    _my_menu(camera)
    assert _count(camera) == base + 1 and _items(camera)[-1:] == ['GRAIN EFFECT'], _items(camera)
