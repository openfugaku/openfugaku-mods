"""X-T3 5.11: the X100VI look's sliders and live pickers (xt3_live_views.c) over the stock menu tree.

From the STOCK look, MENU STYLE > X100VI opens the X100VI look. SHARPNESS, under the SHOOTING MENU's IMAGE
PROCESSING, opens on the slider at the step it holds, its steps listed from the lowest up: a step previews
its value, OK applies it and it reads back when the slider opens again, and BACK after another step puts the
applied step back. LCD BRIGHTNESS, under SET UP > SCREEN SET-UP, opens on the slider with the page transparent
over the live image, and BACK puts its step back. FILM SIMULATION opens on the live picker at the simulation
it holds: focus previews each simulation at once, BACK keeps the focused one and OK applies the original again,
for another simulation and then for one of a group's (ACROS's). The row reads each stock simulation by stock's
badge, an ACROS simulation by its group's. B & W ADJ., the row below FILM SIMULATION, is listed disabled until ACROS is kept and is
disabled again once the original simulation is applied: stock offers it for a monochrome simulation only, and the
rows read that without the menu reopened. A second walkthrough (x100vi_film_choices) lists FILM SIMULATION's
films of a mod after stock's, previews each under its own name, and keeps one with BACK and applies another with OK:
the row (the film's name, or its badge) and the picker's focus show the film chosen, and the original simulation
again afterwards. MENU STYLE > STOCK returns to the STOCK look. Every settled screen has
presented each frame it laid out, Focal reports no error, and no key waited in the runtime's overflow."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from emulator.viewer.xt3_511 import focal_nav as nav
from emulator.viewer.xt3_511.tree_nav import (
    live_apply as _live_apply, live_back as _live_back, live_page as _live_page, live_to as _live_to,
    open_live as _open_live, open_slider as _open_slider, slider_apply as _slider_apply, slider_back as _slider_back,
    slider_step as _step)
from tools.focalized_ui.observation import OPTION_ALLOWED, STATUS_DISABLED, STATUS_ENABLED

from .x100vi_menu import KIND_VALUE, STOCK, STYLES, X100VI, SET_UP, _drawn, _observed, _press, \
    _root, _row, _settled, _text, _to_rows, _tree_up
from .x100vi_setup import _enter, _focus

SHOOTING_MENU, SETUP_TITLE = 'SHOOTING MENU', 'SET UP'
NESTED = 0x40000000                     # FM_STOCK_ACTION_NESTED_KEY: an option of a group (ACROS's)
TAB_LIMIT = 10                          # rail entries: FOCALIZED_RAIL_ENTRIES
ROW_FOCUS = 0x80                        # FOCALIZED_MENU_ROW_FOCUS
ROW_LIMIT = 40                          # rows a page lists at most here
MOD_FILM_FIRST = 0x20                   # lib/films/xt3-choice FILM_BODY_FIRST: a mod's film keys start here
ICON_GLYPHS = 0x10e000                  # focal_xt3_stock_ids.h FOCALIZED_XT3_PLANE_BADGE: stock icons as glyphs


def _depth(camera):
    return _observed(camera).depth


def _badge(text):
    """The text is one stock badge drawn as a glyph (a value row's held option, MenuRows.c)."""
    return len(text) == 1 and ord(text) >= ICON_GLYPHS


def _rail_to(camera, title):
    """The rail down to the first tab titled `title`, then its rows."""
    if not _observed(camera).rail:
        _press(camera, 'left', lambda: _observed(camera).rail == 1, 'the rail')
    seen = []
    for _ in range(TAB_LIMIT):
        seen.append(_text(_observed(camera).title))
        if seen[-1] == title:
            _to_rows(camera)
            return
        before = _observed(camera).tabs[0]
        _press(camera, 'down', lambda before=before: _observed(camera).tabs[0] != before, 'the next tab')
    raise AssertionError(f'no {title} tab on the rail: {seen}')


# ---- The slider ---------------------------------------------------------------------------------------------

def _sharpness(camera, guide):
    label = 'SHARPNESS'
    _focus(camera, label)
    row, observed = _open_slider(camera, label)
    count, original, original_key = observed.option_count, observed.option_index, observed.picker_current
    assert observed.picker_key == original_key, (label, observed.picker_key, original_key)
    other = original + 1 if original + 1 < count else original - 1
    with guide.step(f'Step {label} on its slider'):
        _step(camera, label, other)
    with guide.step(f'Apply {label}'):
        key = _slider_apply(camera, label)
    _, observed = _open_slider(camera, label)
    assert observed.option_index == other and observed.picker_current == key, (
        label, observed.option_index, other, observed.picker_current, key)
    with guide.step(f'Step {label} and leave with BACK'):
        _step(camera, label, original)
        _slider_back(camera, label, other)
    with guide.step(f'Apply {label} > its original step'):
        _step(camera, label, original)
        assert _slider_apply(camera, label) == original_key, label


def _find(camera, label):
    """Focus the row labeled `label` on the shown page, from its first row down; the labels passed name a
    missing row."""
    observed = _observed(camera)
    top = next(i for i in range(observed.row_count) if observed.row_status[i] & ROW_FOCUS)
    while _observed(camera).focused_index > top:
        before = _observed(camera).focused_index
        _press(camera, 'up', lambda before=before: _observed(camera).focused_index != before, 'the row above')
    seen = []
    for _ in range(ROW_LIMIT):
        observed = _observed(camera)
        seen.append(_text(observed.focused_label))
        if seen[-1] == label:
            return observed
        before = observed.focused_index
        if before + 1 >= observed.row_count:
            break
        _press(camera, 'down', lambda before=before: _observed(camera).focused_index != before, 'the next row')
    raise AssertionError(f'no {label} row on {_text(_observed(camera).title)}: {seen}')


def _lcd_brightness(camera, guide):
    label = 'LCD BRIGHTNESS'
    _rail_to(camera, SETUP_TITLE)
    _enter(camera, 'SCREEN SET-UP')
    _find(camera, label)
    with guide.step(f'Open {label} over the live image'):
        row, observed = _open_slider(camera, label)
    original, count = observed.option_index, observed.option_count
    with guide.step(f'Step {label} and leave with BACK'):
        _step(camera, label, original + 1 if original + 1 < count else original - 1)
        _slider_back(camera, label, original)
    depth = _depth(camera)
    _press(camera, 'back', lambda: _depth(camera) == depth - 1, f'{label}: the page beneath')
    _press(camera, 'back', lambda: _depth(camera) == 1 and _text(_observed(camera).title) == SETUP_TITLE,
           'SET UP')


# ---- The live picker ----------------------------------------------------------------------------------------

def _film_simulation(camera, guide):
    """A plain simulation previews, BACK keeps it and OK applies the original again; then a simulation of a
    group (ACROS's) previews, BACK keeps it and OK applies the original again."""
    label = 'FILM SIMULATION'
    _rail_to(camera, SHOOTING_MENU)
    observed = _focus(camera, label)
    below = observed.focused_index + 1
    assert _row(observed, below)[:2] == (KIND_VALUE, STATUS_DISABLED), (_row(observed, below), 'B & W ADJ. below')
    with guide.step(f'Open {label} on the live picker'):
        _, observed = _open_live(camera, label)
    count, original = observed.live_count, observed.live_current
    keys = list(observed.option_keys[:count])
    allowed = [bool(observed.option_allowed[i] & OPTION_ALLOWED) for i in range(count)]
    original_key = keys[original]
    plain = next((i for i in list(range(original + 1, count)) + list(range(original))
                  if allowed[i] and not keys[i] & NESTED), None)
    nested = next((i for i in range(count) if keys[i] & NESTED and allowed[i] and i != original), None)
    assert plain is not None and nested is not None, (label, [hex(key) for key in keys])
    for kind, target in (('another simulation', plain), ('a simulation of a group', nested)):
        if kind != 'another simulation':
            _focus(camera, label)
            _open_live(camera, label)
        with guide.step(f'Focus {label} > {kind}'):
            key = _live_to(camera, label, target)
        with guide.step(f'BACK keeps {label} > {kind}'):
            _live_back(camera, label, key)
        value = _drawn(_observed(camera).focused_value)
        assert _badge(value), (label, kind, value)
        if keys[target] & NESTED:
            assert _row(_observed(camera), below)[:2] == (KIND_VALUE, STATUS_ENABLED), (
                _row(_observed(camera), below), 'B & W ADJ. below an ACROS simulation')
        _, observed = _open_live(camera, label)
        assert observed.live_current == target, (label, observed.live_current, target)
        with guide.step(f'Apply {label} > its original simulation'):
            _live_apply(camera, label, original, original_key)
        assert _row(_observed(camera), below)[:2] == (KIND_VALUE, STATUS_DISABLED), (
            _row(_observed(camera), below), 'B & W ADJ. below the original simulation')


def _film_choices(camera, guide):
    """The picker lists the mod's films after stock's; choosing one shows it in its row and in the picker's
    focus, whether kept with BACK or applied with OK, and applying a stock film shows that again."""
    label = 'FILM SIMULATION'
    _rail_to(camera, SHOOTING_MENU)
    observed = _focus(camera, label)
    row_original = _drawn(observed.focused_value)
    assert _badge(row_original), (label, 'the row shows no badge', row_original)
    with guide.step(f'Open {label} on the live picker'):
        _, observed = _open_live(camera, label)
    count, original = observed.live_count, observed.live_current
    keys = list(observed.option_keys[:count])
    mods = [i for i, key in enumerate(keys) if key >= MOD_FILM_FIRST and not key & NESTED]
    assert mods, f'{label} lists no film of a mod: {[hex(key) for key in keys]}'
    allowed = [i for i in mods if observed.option_allowed[i] & OPTION_ALLOWED]
    assert len(allowed) >= 2, (label, [hex(keys[i]) for i in mods], 'allowed', allowed)
    original_key = keys[original]
    assert original_key < MOD_FILM_FIRST, (label, hex(original_key), 'the camera starts on a stock film')

    # Every film of a mod previews under its own name, and the picker holds it.
    names = {}
    with guide.step(f'Focus {label} > each film of a mod'):
        for index in allowed:
            key = _live_to(camera, label, index)
            observed = _observed(camera)
            name = _text(observed.live_name)
            assert name and name not in names.values(), (label, hex(key), name, names)
            assert observed.picker_current == key, (label, hex(key), hex(observed.picker_current))
            names[index] = name
    first, second = allowed[0], allowed[-1]
    key = _live_to(camera, label, first)
    with guide.step(f'BACK keeps {label} > {names[first]}'):
        _live_back(camera, label, key)
    row = _drawn(_observed(camera).focused_value)
    assert row == names[first] or (_badge(row) and row != row_original), (label, 'the row after BACK', row, names[first])
    with guide.step(f'Open {label} again'):
        _, observed = _open_live(camera, label)
    assert observed.live_current == first and _text(observed.live_name) == names[first], (
        label, observed.live_current, first, _text(observed.live_name), names[first])

    # OK applies another film of the mod, and then a stock film again.
    with guide.step(f'Apply {label} > {names[second]}'):
        _live_apply(camera, label, second, keys[second])
    row = _drawn(_observed(camera).focused_value)
    assert row == names[second] or (_badge(row) and row != row_original), (label, 'the row after OK', row, names[second])
    _focus(camera, label)
    _open_live(camera, label)
    assert _observed(camera).live_current == second, (label, _observed(camera).live_current, second)
    with guide.step(f'Apply {label} > its original simulation'):
        _live_apply(camera, label, original, original_key)
    assert _drawn(_observed(camera).focused_value) == row_original, (
        label, 'the row after the original', _drawn(_observed(camera).focused_value), row_original)


@card_files({'FUJIMOD/SETTINGS.JSN': b'{"menu":{"style":"x100vi"}}'})
@walkthrough('Choose a film simulation of a mod in the X100VI look on the X-T3', role='test', feature='focalized_ui')
def x100vi_film_choices(camera, guide):
    assert nav.local_int(camera, 'xt3_style') == X100VI
    with guide.step('MENU/OK opens the X100VI menu'):
        camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
        _settled(camera, 'the X100VI menu')
    _film_choices(camera, guide)
    camera.press('back', until=lambda: nav.state(camera).open_page == 0, description='the menu to close')
    assert camera.menu_open() == 0 and camera.mod_value('FM_FocalHost_inputOverflowCount') == 0


@walkthrough('Use sliders and live pickers in the X100VI look on the X-T3', role='test', feature='focalized_ui')
def x100vi_live_values(camera, guide):
    assert nav.local_int(camera, 'xt3_style') == STOCK

    # STOCK look: SET UP > FUJIMOD SET-UP > MENU STYLE > X100VI opens FUJIMOD SET-UP on MENU STYLE.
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
    assert _live_page(camera) == 0

    _rail_to(camera, SHOOTING_MENU)
    _sharpness(camera, guide)
    _lcd_brightness(camera, guide)
    _film_simulation(camera, guide)

    # MENU STYLE > STOCK, under SET UP > FUJIMOD SET-UP, returns to the STOCK look.
    _rail_to(camera, SETUP_TITLE)
    _enter(camera, 'FUJIMOD SET-UP')
    _choose_live_style(camera, guide)


def _choose_live_style(camera, guide):
    """MENU STYLE > STOCK from FUJIMOD SET-UP, open on the shown page."""
    _focus(camera, 'MENU STYLE')
    observed = _observed(camera)
    depth = observed.depth
    _press(camera, 'menu_ok', lambda: _observed(camera).picker == 1 and _observed(camera).option_count == len(STYLES),
           'the MENU STYLE picker')
    while _observed(camera).option_index != STOCK:
        before = _observed(camera).option_index
        _press(camera, 'up', lambda before=before: _observed(camera).option_index != before, 'the style')
    with guide.step('Choose MENU STYLE > STOCK'):
        camera.press('menu_ok', until=lambda: nav.local_int(camera, 'xt3_style') == STOCK,
                     description='MENU STYLE STOCK')
    camera.wait_until(lambda: nav.local_int(camera, 'xt3_tree') == 0 and nav.page_open(camera), 'the STOCK menu')
    _settled(camera, 'the STOCK menu')
    assert depth >= 2
    nav.close_page(camera)
