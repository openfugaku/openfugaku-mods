"""X-T3 5.11: the pages the mods add open in the X100VI look, and every option of their rows applies there.

The card's mods put pages and rows into stock's lists (FILM EFFECTS with FILM BORDERS, GRAIN EFFECT, FUJIMOD with
FILM ICONS, TONE CURVE, RECIPES, and under SET UP DEVTOOLS and HIDE FILMS). They are lib/menu/xpp's own tables,
which the menu provider reads like stock's: each opens as a page of the tree, never a hand-off to stock's menu. In
each page every row is visited with the d-pad: a value's picker applies each of its other options and then its
original one, an ON/OFF row flips and flips back, a page below it opens and is visited the same way, and BACK returns
the focus to the row that opened the page. TONE CURVE is the Focal editor over the live image: UP changes the
highlights, RIGHT moves to the shadows, BACK puts the opening values back and OK keeps them. RECIPES lists its
catalog in pages: NEXT and PREV keep the picker open and list the next or the previous page. No row reads as a page
of stock's menu except the screens stock draws itself, and the X100VI look stays up throughout."""
import struct
from pathlib import Path

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from emulator.viewer.xt3_511 import focal_nav as nav
from tools.focalized_ui.observation import ROW_FOCUS, STATUS_ENABLED
from .x100vi_menu import (KIND_VALUE, SHOOTING_MENU, X100VI, _apply_option, _apply_record, _observed, _open_picker,
                          _press, _row, _settled, _text, _to_rows, _tree_up)

FOLDER = Path(__file__).resolve().parents[3] / 'recipes/optional/preloaded'
RECIPE_FILES = {path.relative_to(FOLDER).as_posix(): path.read_bytes()   # the recipes the mod's catalog lists
                for path in sorted((FOLDER / 'FUJIMOD/RECIPES').glob('*.JSN'))}
KIND_PAGE = 0                           # enum FM_MenuKind
STOCK_SCREENS = ('PIXEL MAPPING', 'EDIT/SAVE CUSTOM SETTING', 'MF ASSIST', 'FOCUS AREA', 'DRIVE SETTING')
REC_PAGES = ('FILM EFFECTS', 'GRAIN EFFECT', 'FUJIMOD', 'TONE CURVE')     # pages on the SHOOTING MENU's I.Q. rows
RECIPES = 'RECIPES'                     # recipes/xp4/chooser.c: a paged catalog on the SHOOTING MENU
SETUP_PAGES = ('DEVTOOLS', 'HIDE FILMS')                                  # pages under SET UP
TONE_CURVE = 'TONE CURVE'
RECIPE_LIMIT = 60_000_000_000           # instructions a recipe may take to apply
PAGE_LIMIT = 8                          # nested page levels a visit follows
ROW_LIMIT = 80                          # rows a search moves through
TONE_MIN, TONE_MAX = -2, 4              # xt3_tone_curve.c XT3_TC_MIN, XT3_TC_MAX
TONE_STATE = '<IIiiiiI'                 # struct Focalized_Xt3ToneCurveState: open selected highlight shadow
                                        # saved_highlight saved_shadow apply_count
PREV, NEXT = '< PREV', 'NEXT >'         # recipes/xp4/chooser.c rows that turn the page


def _focusable(observed):
    """Indices of the listed rows focus can land on, in order."""
    count = min(observed.row_count, len(observed.rows))
    return [index for index in range(count) if observed.row_status[index] & ROW_FOCUS]


def _label(camera):
    return _text(_observed(camera).focused_label)


def _goto(camera, index):
    """Move the focus to listed row `index` with UP and DOWN."""
    while _observed(camera).focused_index != index:
        before = _observed(camera).focused_index
        _press(camera, 'down' if index > before else 'up',
               lambda before=before: _observed(camera).focused_index != before, f'row {index}')


def _focus_label(camera, label):
    """Focus the first row labeled `label` of the page shown: DOWN from the top of its focusable rows."""
    observed = _observed(camera)
    rows = _focusable(observed)
    assert rows, (label, 'no focusable row', _text(observed.title))
    _goto(camera, rows[0])
    for index in rows:
        _goto(camera, index)
        if _label(camera) == label:
            return index
    raise AssertionError(f'no {label} row in {_text(_observed(camera).title)}')


def _tone(camera):
    """struct Focalized_Xt3ToneCurveState as the editor holds it."""
    size = struct.calcsize(TONE_STATE)
    fields = 'open selected highlight shadow saved_highlight saved_shadow apply_count'.split()
    return dict(zip(fields, struct.unpack(TONE_STATE, camera.read(camera.mod_address('Focalized_xt3ToneCurveState'),
                                                                 size))))


def _open_page(camera, label):
    """OK on the focused PAGE row: the page opens as a page of the tree (one level deeper, the look still up)."""
    depth = _observed(camera).depth
    _press(camera, 'menu_ok', lambda: _observed(camera).depth > depth or not _tree_up(camera), f'the page {label}')
    assert _tree_up(camera), f'{label}: the page handed off to stock\'s menu'
    observed = _observed(camera)
    assert observed.depth == depth + 1, (label, depth, observed.depth)
    return observed


def _leave_page(camera, label, index):
    """BACK to the page below, whose focus is the row that opened it."""
    depth = _observed(camera).depth
    _press(camera, 'back', lambda: _observed(camera).depth == depth - 1, f'back from {label}')
    observed = _observed(camera)
    assert _tree_up(camera) and observed.focused_index == index and _text(observed.focused_label) == label, (
        label, index, observed.focused_index, _text(observed.focused_label))


def _vary(camera, guide, label, report):
    """Apply every other option of the focused value, then its original option."""
    picker = _open_picker(camera, label)
    count = picker.option_count
    keys = list(picker.option_keys[:count])
    allowed = [bool(picker.option_allowed[i] & 1) for i in range(count)]
    original = keys.index(picker.picker_current) if picker.picker_current in keys else picker.option_index
    others = [i for i in range(count) if i != original and allowed[i]]
    for position, option in enumerate(others):
        with guide.step(f'Choose {label} > option {option + 1} of {count}'):
            _apply_option(camera, option, label)
        assert _tree_up(camera), f'{label}: the X100VI look closed on option {option}'
        _open_picker(camera, label)
    with guide.step(f'Choose {label} > its original option'):
        _apply_option(camera, original, label)
    assert _tree_up(camera), f'{label}: the X100VI look closed'
    report.append((label, 'value', count, len(others) + 1))


def _flip(camera, guide, label, report):
    """OK on an ON/OFF row flips it in place; again flips it back."""
    for turn in ('flip', 'restore'):
        applied = _observed(camera).applied_count
        with guide.step(f'Toggle {label} ({turn})'):
            _press(camera, 'menu_ok', lambda applied=applied: _observed(camera).applied_count != applied,
                   f'{label} to toggle')
        assert _tree_up(camera), f'{label}: the X100VI look closed'
    report.append((label, 'toggle', 2, 2))


def _edit_tone_curve(camera, guide, report):
    """The editor over the live image: UP steps the highlights, RIGHT moves to the shadows, BACK puts the
    opening values back, OK keeps them."""
    assert not _tone(camera)['open']
    with guide.step('Open TONE CURVE'):
        observed = _open_page(camera, TONE_CURVE)
    below = observed.depth - 1
    state = _tone(camera)
    assert state['open'] == 1 and state['selected'] == 0, state
    highlight, shadow = state['highlight'], state['shadow']
    # A key that moves the highlights from where they stand, and the one that moves them back.
    toward, away = ('up', 'down') if highlight < TONE_MAX else ('down', 'up')
    moved = highlight + (1 if toward == 'up' else -1)
    applied = state['apply_count']
    with guide.step('Step the highlights'):
        _press(camera, toward, lambda: _tone(camera)['apply_count'] != applied, 'the highlights to step')
    assert _tone(camera)['highlight'] == moved and _tree_up(camera), (state, _tone(camera))
    with guide.step('Move to the shadows'):
        _press(camera, 'right', lambda: _tone(camera)['selected'] == 1, 'the shadows')
    stepper = 'up' if shadow < TONE_MAX else 'down'
    applied = _tone(camera)['apply_count']
    with guide.step('Step the shadows'):
        _press(camera, stepper, lambda: _tone(camera)['apply_count'] != applied, 'the shadows to step')
    assert _tone(camera)['shadow'] == shadow + (1 if stepper == 'up' else -1), (shadow, _tone(camera))
    with guide.step('BACK puts the opening values back'):
        _press(camera, 'back', lambda: not _tone(camera)['open'], 'the editor to cancel')
    camera.wait_until(lambda: _observed(camera).depth == below, 'the page to end')
    cancelled = _tone(camera)
    assert (cancelled['highlight'], cancelled['shadow']) == (highlight, shadow) and _tree_up(camera), (
        highlight, shadow, cancelled)
    # OK keeps what was set; the same again the other way puts the highlights back.
    for turn, key, wanted in (('keep', toward, moved), ('restore', away, highlight)):
        _open_page(camera, TONE_CURVE)
        applied = _tone(camera)['apply_count']
        _press(camera, key, lambda applied=applied: _tone(camera)['apply_count'] != applied,
               f'the highlights to {turn}')
        with guide.step(f'OK keeps the highlights ({turn})'):
            _press(camera, 'menu_ok', lambda: not _tone(camera)['open'], 'the editor to keep')
        camera.wait_until(lambda: _observed(camera).depth == below, 'the page to end')
        assert _tone(camera)['highlight'] == wanted and _tree_up(camera), (turn, wanted, _tone(camera))
    report.append((TONE_CURVE, 'editor', 2, 2))


def _page_up(camera):
    """The first label of the picker's option `index`."""
    return _text(_observed(camera).option_label)


def _vary_recipes(camera, guide, report):
    """RECIPES: PREV and NEXT turn the page with the picker open; a recipe applies and closes it."""
    label = RECIPES
    picker = _open_picker(camera, label)
    count = picker.option_count
    assert count > 1, f'{label}: the catalog lists {count} rows'
    last = count - 1
    # Move to the last row: NEXT when the catalog has more than a page.
    for _ in range(last):
        before = _observed(camera).option_index
        _press(camera, 'down', lambda before=before: _observed(camera).option_index != before, 'the next option')
    paged = _page_up(camera) == NEXT
    if paged:
        applied = _observed(camera).applied_count
        with guide.step('RECIPES > NEXT turns the page with the list open'):
            _press(camera, 'menu_ok', lambda: _observed(camera).applied_count != applied, 'NEXT to turn the page')
        observed = _observed(camera)
        assert observed.picker == 1 and _tree_up(camera), 'NEXT closed the list'
        # The page now lists PREV first.
        while _observed(camera).option_index != 0:
            before = _observed(camera).option_index
            _press(camera, 'up', lambda before=before: _observed(camera).option_index != before, 'the first option')
        assert _page_up(camera) == PREV, (_page_up(camera), 'the first row of the second page')
        applied = _observed(camera).applied_count
        with guide.step('RECIPES > PREV turns the page back'):
            _press(camera, 'menu_ok', lambda: _observed(camera).applied_count != applied, 'PREV to turn the page')
        assert _observed(camera).picker == 1 and _tree_up(camera), 'PREV closed the list'
        while _observed(camera).option_index != 0:
            before = _observed(camera).option_index
            _press(camera, 'up', lambda before=before: _observed(camera).option_index != before, 'the first option')
        assert _page_up(camera) not in (PREV, NEXT, ''), (_page_up(camera), 'the first row of the first page')
    else:
        while _observed(camera).option_index != 0:
            before = _observed(camera).option_index
            _press(camera, 'up', lambda before=before: _observed(camera).option_index != before, 'the first option')
    applied = _observed(camera).applied_count
    try:
        with guide.step('Choose RECIPES > the first recipe'):
            # The recipe loads from the SD card and applies its settings one by one: the picker leaves when
            # that has run, which takes the camera far longer than any other apply.
            camera.press('menu_ok', until=lambda: _observed(camera).picker == 0 and
                         _observed(camera).applied_count != applied, description='a recipe to apply',
                         instruction_limit=RECIPE_LIMIT)
            _settled(camera, 'the recipe applied')
    except TimeoutError as error:
        observed = _observed(camera)
        def counters():
            status = camera.focal_status()
            return status.laid_out, status.requested, status.presented, status.last_input
        status, health = counters(), camera.focal_health()
        camera.settle(250_000_000)
        later = counters()
        try:
            camera.press('back', until=lambda: _observed(camera).depth == 1, description='the picker to leave')
            back = 'BACK closed the picker'
        except TimeoutError:
            back = f'BACK did not close it (depth {_observed(camera).depth})'
        with guide.step('RECIPES: where the first recipe stopped'):
            pass
        raise AssertionError(f'RECIPES: the first recipe was not applied: {error}; picker {observed.picker}, '
                             f'applied {observed.applied_count} (was {applied}), option {observed.option_index} of '
                             f'{observed.option_count}, depth {observed.depth}, title {_text(observed.title)!r}, '
                             f'apply record {_apply_record(camera)}, frames {status} then {later}, {back}, '
                             f'health {health}') from None
    assert _tree_up(camera), 'RECIPES: the X100VI look closed'
    report.append((label, 'catalog', count, 3 if paged else 1))


def _visit(camera, guide, path, report, handoffs, level=0):
    """Visit every focusable row of the page shown: value rows vary, toggles flip, pages open and are visited."""
    assert level < PAGE_LIMIT, path
    observed = _observed(camera)
    rows = _focusable(observed)
    depth = observed.depth
    assert rows, f'{" > ".join(path)}: no row to visit'
    _goto(camera, rows[0])
    visited = []
    for index in rows:
        _goto(camera, index)
        observed = _observed(camera)
        label = _text(observed.focused_label)
        kind, status, toggle = _row(observed, index)
        visited.append((index, label, kind, toggle))
        assert status == STATUS_ENABLED, (path, label, status)
        if kind == KIND_PAGE and label in STOCK_SCREENS:
            handoffs.append(label)
            continue
        if kind == KIND_PAGE and label == TONE_CURVE:
            _edit_tone_curve(camera, guide, report)
        elif kind == KIND_PAGE:
            with guide.step(f'Open {label}'):
                _open_page(camera, label)
            _visit(camera, guide, path + [label], report, handoffs, level + 1)
            _leave_page(camera, label, index)
        elif kind == KIND_VALUE and label == RECIPES:
            _vary_recipes(camera, guide, report)
        elif kind == KIND_VALUE and toggle:
            _flip(camera, guide, label, report)
        elif kind == KIND_VALUE:
            _vary(camera, guide, label, report)
        else:
            raise AssertionError(f'{" > ".join(path)} > {label}: a row of kind {kind}')
    report.append((' > '.join(path), 'page', len(visited), len(visited)))
    return visited


def _rail_to_title(camera, wanted):
    """The rail on the tab titled `wanted`, then its rows."""
    if not _observed(camera).rail:
        _press(camera, 'left', lambda: _observed(camera).rail == 1, 'the rail')
    for _ in range(10):
        if _text(_observed(camera).title) == wanted:
            break
        before = _observed(camera).tabs[0]
        _press(camera, 'down', lambda before=before: _observed(camera).tabs[0] != before, 'the next tab')
    assert _text(_observed(camera).title) == wanted, (wanted, _text(_observed(camera).title))
    _to_rows(camera)


def _visit_labeled(camera, guide, labels, report, handoffs):
    """On the tab shown, visit the rows named `labels` (in the order the tab lists them)."""
    found, seen = {}, []
    observed = _observed(camera)
    rows = _focusable(observed)
    _goto(camera, rows[0])
    for index in rows:
        _goto(camera, index)
        label = _label(camera)
        seen.append(label)
        if label in labels and label not in found:
            found[label] = index
        if len(found) == len(labels):
            break
    missing = [label for label in labels if label not in found]
    assert not missing, f'rows not listed: {missing}; found {found}; the rows listed {seen}'
    for label, index in sorted(found.items(), key=lambda item: item[1]):
        _goto(camera, index)
        observed = _observed(camera)
        kind, _, toggle = _row(observed, index)
        if kind == KIND_PAGE and label == TONE_CURVE:
            _edit_tone_curve(camera, guide, report)
        elif kind == KIND_PAGE:
            with guide.step(f'Open {label}'):
                _open_page(camera, label)
            _visit(camera, guide, [label], report, handoffs)
            _leave_page(camera, label, index)
        elif kind == KIND_VALUE and label == RECIPES:
            _vary_recipes(camera, guide, report)
        else:
            raise AssertionError(f'{label}: a row of kind {kind}, not a page or the RECIPES value')


@card_files({'FUJIMOD/SETTINGS.JSN': b'{"menu":{"style":"x100vi"}}', **RECIPE_FILES})
@walkthrough('Open the pages the mods add in the X100VI look on the X-T3', role='test', feature='focalized_ui')
def x100vi_mod_pages(camera, guide):
    assert nav.local_int(camera, 'xt3_style') == X100VI
    with guide.step('MENU/OK opens the X100VI menu'):
        camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
        _settled(camera, 'the X100VI menu')
    report, handoffs = [], []

    # RECIPES' catalog of pages, SET UP's pages, then the SHOOTING MENU's pages and TONE CURVE.
    _to_rows(camera)
    _visit_labeled(camera, guide, (RECIPES,), report, handoffs)
    _rail_to_title(camera, 'SET UP')
    _visit_labeled(camera, guide, SETUP_PAGES, report, handoffs)
    _rail_to_title(camera, SHOOTING_MENU)
    _visit_labeled(camera, guide, REC_PAGES, report, handoffs)

    assert not handoffs, handoffs
    covered = {entry[0].split(' > ')[0] for entry in report}
    wanted = set(REC_PAGES) | set(SETUP_PAGES) | {RECIPES}
    assert wanted <= covered, (sorted(wanted - covered), report)
    assert _tree_up(camera)
    camera.press('back', until=lambda: nav.state(camera).open_page == 0, description='the menu to close')
    assert camera.menu_open() == 0 and camera.mod_value('FM_FocalHost_inputOverflowCount') == 0
