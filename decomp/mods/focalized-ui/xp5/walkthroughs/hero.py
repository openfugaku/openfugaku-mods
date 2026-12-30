"""X-Processor 5: the release's Focalized UI flow (tools/walkthroughs/release-heroes.json) on the SD card's menu.

The shared tour (../../walkthroughs/hero.py) reads the X70's stock menu nodes and edits TIME DIFFERENCE, whose
editor these bodies leave to stock. These guides carry the shared guides' names and scenarios, so the release's
contract is the same: a list and its choices, FILM SIMULATION's own list, the tab rail, and a value set on a page
below SET UP. Keys only; the menu's state is read from what it publishes (tools/focalized_ui/observation.py), and
IMAGE QUALITY also from stock's settings store."""
import re

from fujimod.walkthroughs import walkthrough

from tools.focalized_ui.observation import ROW_STATUS, STATUS_ENABLED, shown_texts
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.heroes import scenario

IMAGE_QUALITY, FILM_SIMULATION = 'IMAGE QUALITY', 'FILM SIMULATION'
SET_UP, SOUND_SET_UP, AF_BEEP = 'SET UP', 'SOUND SET-UP', 'AF BEEP VOL.'
# Stock titles the page SOUND SET-UP opens differently from its row.
SOUND_PAGE = 'SOUND SETTING'
# Stock's option lists, in its order.
QUALITIES = ('FINE', 'NORMAL', 'FINE+RAW', 'NORMAL+RAW', 'RAW')
BEEP_LEVELS = 4
# Stock dims FILM SIMULATION unless this dial, on the bodies that have it, stands at C.
FILM_DIAL, MENU_POSITION = 'film_simulation_dial', 'C'
ROW_LIMIT = 64


def _wait(camera, description, predicate):
    """The menu's publication once `predicate` accepts it."""
    found = []

    def ready():
        seen = camera.focalized_ui_menu.observed(camera.board)
        if seen is None or seen.leaving or not predicate(seen):
            return False
        found[:] = [seen]
        return True
    camera.wait_until(ready, description, seconds=5)
    return found[0]


def _press(camera, key, description, predicate):
    camera.press(key, capture=False)
    return _wait(camera, description, predicate)


def _plain(text):
    """A caption without the pictures of stock's font it may begin with."""
    return re.sub('^[\ue000-\uf8ff ]+', '', text)


def _title(seen):
    return _plain(shown_texts(seen)['title'])


def _label(seen):
    return _plain(shown_texts(seen)['focused_label'])


def _film_dial(camera, guide, position):
    if FILM_DIAL in camera.catalog.data['inputs']['positions']:
        camera.return_to_shooting()
        with guide.step(f'Turn the film simulation dial to {position}'):
            camera.set_input(FILM_DIAL, 'position', position=position)
            camera.settle(camera.ticks_per_second)


def _open(camera, guide):
    camera.return_to_shooting()
    camera.settle(camera.ticks_per_second)
    with guide.step('Press MENU/OK to open the shooting menu'):
        for _ in range(10):
            camera.press('menu', capture=False)
            if camera.focalized_ui_menu.open(camera.board):
                break
            # Until the saved MENU STYLE has been read, MENU/OK opens stock's menu.
            camera.settle(camera.ticks_per_second)
            camera.return_to_shooting()
            camera.settle(camera.ticks_per_second)
        seen = _wait(camera, 'the shooting menu', lambda seen: seen.depth == 1)
        assert seen.tab_count and seen.row_count and _title(seen), 'the menu opened empty'
    return seen


def _close(camera, guide):
    with guide.step('Press DISP/BACK until live view returns'):
        for _ in range(4):
            camera.press('back', capture=False)
            if camera.focalized_ui_menu.closed(camera.board):
                break
        camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board), 'the menu closed', seconds=5)
        camera.return_to_shooting()


def _rail(camera, seen):
    return seen if seen.rail else _press(camera, 'left', 'focus on the tabs', lambda seen: seen.rail)


def _tab(camera, seen, accepts, description):
    """Step the focused rail down to the first tab `accepts`, once around at most."""
    for _ in range(seen.tab_count):
        if accepts(seen):
            return seen
        tab = seen.tab
        seen = _press(camera, 'down', 'the next tab', lambda seen: seen.rail and seen.tab != tab)
    assert accepts(seen), f'the rail reaches no {description}'
    return seen


def _enter(camera, seen):
    return _press(camera, 'right', 'focus on the rows', lambda seen: not seen.rail)


def _row(camera, seen, label):
    """Focus the row named `label` of the page shown."""
    first = seen.focused_index
    for _ in range(ROW_LIMIT):
        if _label(seen) == label:
            assert seen.row_status[seen.focused_index] & ROW_STATUS == STATUS_ENABLED, f'{label} is dimmed'
            return seen
        index = seen.focused_index
        seen = _press(camera, 'down', 'the next row', lambda seen: seen.focused_index != index)
        if seen.focused_index == first:
            break
    raise AssertionError(f'no {label} row on {_title(seen)}')


def _options(camera, row):
    return _press(camera, 'ok', f'the {row} choices', lambda seen: seen.picker)


def _every_option(camera, guide, row, *, names=None, count=None, stock=None):
    """Choose every option of the focused row, the one it held last. Each stands in the row afterwards, is the one
    its list opens on again, and changes stock's own setting where `stock` reads it."""
    with guide.step(f'Open {row} choices'):
        seen = _options(camera, row)
        camera.capture()
    expected = len(names) if names else count
    assert seen.option_count == expected, (row, seen.option_count)
    original, held = seen.option_index, None if stock is None else stock()
    values, stored = [], []
    for index in [at for at in range(expected) if at != original] + [original]:
        while seen.option_index != index:
            at = seen.option_index
            seen = _press(camera, 'down' if index > at else 'up', 'another choice',
                          lambda seen: seen.picker and seen.option_index != at)
        label, key = _plain(shown_texts(seen)['popup_focused_label']), seen.option_keys[index]
        assert names is None or label == names[index], (row, index, label)
        with guide.step(f'Apply {row} > {label or index + 1}'):
            seen = _press(camera, 'ok', f'{row} with its new value', lambda seen: not seen.picker)
            if stock is not None:
                before = held
                camera.wait_until(lambda: stock() != before, f"{label} in stock's setting", seconds=5)
                held = stock()
                stored.append(held)
            camera.settle(camera.ticks_per_second)
            values.append(shown_texts(_wait(camera, row, lambda seen: not seen.picker))['focused_value'])
            camera.capture()
        seen = _options(camera, row)
        assert (seen.option_index, seen.picker_current) == (index, key), (row, label, seen.option_index)
    assert len(set(values)) == expected and all(values), (row, values)
    assert len(set(stored)) == len(stored), (row, stored)
    guide.report.setdefault('choices', {})[row] = dict(shown=values, stock=stored)
    with guide.step(f'Press DISP/BACK to close {row}'):
        return _press(camera, 'back', f'the {row} row', lambda seen: not seen.picker)


@needs_linked('Focalized_xp5CameraState')
@walkthrough('Focalized UI shooting settings on X-Processor 5', role='test', feature='focalized_ui')
def focalized_ui_shooting(camera, guide):
    located = camera.catalog.data['observation']['image_quality']
    # The committed setting where the body names one: its quality word can follow the cursor of stock's own list.
    quality = located.get('store', located['quality'])

    def stock_quality():
        return int.from_bytes(bytes(camera.board.read_memory(quality['address'], quality['width'])), 'little')

    _film_dial(camera, guide, MENU_POSITION)
    with scenario(guide, 'focalized-list-and-popup'):
        seen = _open(camera, guide)
        with guide.step(f'Choose {IMAGE_QUALITY}'):
            seen = _tab(camera, _rail(camera, seen), lambda seen: seen.tab == 0, 'first tab')
            page = _title(seen)
            seen = _row(camera, _enter(camera, seen), IMAGE_QUALITY)
        seen = _every_option(camera, guide, IMAGE_QUALITY, names=QUALITIES, stock=stock_quality)

        with guide.step(f'Choose {FILM_SIMULATION}'):
            seen = _row(camera, seen, FILM_SIMULATION)
            value = shown_texts(seen)['focused_value']
        with guide.step(f'Press MENU/OK to open {FILM_SIMULATION}'):
            seen = _press(camera, 'ok', f'the {FILM_SIMULATION} list',
                          lambda seen: seen.picker or seen.live_picker or seen.depth > 1)
            camera.capture()
        with guide.step(f'Press DISP/BACK to return to {page}'):
            seen = _press(camera, 'back', page,
                          lambda seen: seen.depth == 1 and not seen.picker and not seen.live_picker)
            assert (_title(seen), _label(seen), shown_texts(seen)['focused_value']) == (page, FILM_SIMULATION, value)
    _close(camera, guide)
    _film_dial(camera, guide, camera.catalog.data['boot']['run_defaults'].get(FILM_DIAL))


@needs_linked('Focalized_xp5CameraState')
@walkthrough('Focalized UI setup on X-Processor 5', role='test', feature='focalized_ui')
def focalized_ui_setup(camera, guide):
    with scenario(guide, 'focalized-tabs-and-editor'):
        seen = _open(camera, guide)
        with guide.step('Press LEFT to focus the tab rail'):
            seen = _rail(camera, seen)
        with guide.step(f'Choose {SET_UP}'):
            seen = _tab(camera, seen, lambda seen: _title(seen) == SET_UP, SET_UP)
            camera.capture()
        with guide.step(f'Open {SOUND_SET_UP}'):
            _row(camera, _enter(camera, seen), SOUND_SET_UP)
            seen = _press(camera, 'ok', SOUND_SET_UP, lambda seen: seen.depth == 2 and not seen.picker)
            assert _title(seen) == SOUND_PAGE, _title(seen)
        with guide.step(f'Choose {SOUND_SET_UP} > {AF_BEEP}'):
            _row(camera, seen, AF_BEEP)
        _every_option(camera, guide, AF_BEEP, count=BEEP_LEVELS)
        with guide.step(f'Return to {SET_UP}'):
            seen = _press(camera, 'back', SET_UP, lambda seen: seen.depth == 1)
            assert (_title(seen), _label(seen)) == (SET_UP, SOUND_SET_UP), (_title(seen), _label(seen))
        with guide.step(f'Press LEFT to focus the {SET_UP} tab'):
            seen = _rail(camera, seen)
        tab = seen.tab
        with guide.step('Press DOWN to select the next tab'):
            seen = _press(camera, 'down', 'the next tab', lambda seen: seen.rail and seen.tab != tab)
            assert _title(seen) != SET_UP, _title(seen)
            camera.capture()
    _close(camera, guide)
