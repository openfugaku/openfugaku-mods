"""X-T4 2.12: the release's Focalized UI flow (tools/walkthroughs/release-heroes.json) in the X100VI look.

The shared tour (../../walkthroughs/hero.py) shows the sectioned menu of the Focalized session, which this body does
not link: its menu stack draws stock's menu tree (xt3_menu_tree.c). These guides carry the shared guides' names, so
the release's contract is the same: a list and its choices, FILM SIMULATION's own screen, the tab rail, and a value
editor. This menu's editor is the slider (xt3_live_views.c); TIME DIFFERENCE, which the shared tour edits, opens
stock's own screen here. Keys only; the menu's state is read from what it publishes."""
import unicodedata

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import tree_nav as nav
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.heroes import scenario

SHOOTING_MENU, SET_UP = 'SHOOTING MENU', 'SET UP'
IMAGE_QUALITY, FILM_SIMULATION = 'IMAGE QUALITY', 'FILM SIMULATION'
# Stock's options, in its order.
QUALITIES = ('FINE', 'NORMAL', 'FINE+RAW', 'NORMAL+RAW', 'RAW')
SCREEN_SET_UP, BRIGHTNESS, GUIDELINE = 'SCREEN SET-UP', 'LCD BRIGHTNESS', 'FRAMING GUIDELINE'
GUIDELINES = ('GRID 9', 'GRID 24', 'HD FRAMING')


def _title(camera):
    return nav.text(nav.observed(camera).title)


def _pictogram(text):
    """One of stock's pictograms alone: a private-use code point."""
    return len(text) == 1 and unicodedata.category(text) == 'Co'


def _every_option(camera, guide, row, names):
    """Choose each option of the focused value row in its list, the one it held last. Every choice reaches stock, shows
    in the row (its caption, or stock's pictogram of it) and is the option the list opens on again."""
    shown = set()
    with guide.step(f'Open {row} choices'):
        opened = nav.open_picker(camera, row)
    original = opened.option_index
    assert opened.option_count == len(names), (row, opened.option_count)
    for index in [i for i in range(len(names)) if i != original] + [original]:
        nav.to_option(camera, index)
        label = nav.text(nav.observed(camera).option_label)
        assert label == names[index], (row, index, label)
        with guide.step(f'Apply and confirm {label}'):
            key = nav.apply_option(camera, index, row)
            record = nav.apply_record(camera)
            assert (record['key'], record['stage']) == (key, nav.APPLY_DONE), (row, label, record)
            value = nav.observed(camera).focused_value
            assert nav.text(value) == label or _pictogram(nav.text(value)), (row, label, nav.drawn(value))
            shown.add(nav.drawn(value))
        opened = nav.open_picker(camera, row)
        assert (opened.option_index, opened.picker_current) == (index, key), (row, label, opened.option_index)
    assert len(shown) == len(names), (row, shown)
    with guide.step(f'Press BACK to close {row}'):
        nav.press(camera, 'back', lambda: nav.observed(camera).picker == 0, f'the {row} list to close')


def _page_back(camera, title):
    depth = nav.observed(camera).depth
    nav.press(camera, 'back', lambda: nav.observed(camera).depth == depth - 1, title)
    assert _title(camera) == title, _title(camera)


@card_files(nav.DEFAULT_LOOK)
@walkthrough('Focalized UI shooting settings on the X-T4', role='test', feature='focalized_ui')
def focalized_ui_shooting(camera, guide):
    with scenario(guide, 'focalized-list-and-popup'):
        with guide.step(f'Press MENU/OK to open the {SHOOTING_MENU} list'):
            nav.open_menu(camera)
            assert _title(camera) == SHOOTING_MENU, _title(camera)
        with guide.step(f'Choose {IMAGE_QUALITY}'):
            nav.find_label(camera, IMAGE_QUALITY)
        _every_option(camera, guide, IMAGE_QUALITY, QUALITIES)

        with guide.step(f'Choose {FILM_SIMULATION}'):
            nav.find_label(camera, FILM_SIMULATION)
        with guide.step(f'Press MENU/OK to open {FILM_SIMULATION}'):
            nav.open_live(camera, FILM_SIMULATION)
        with guide.step('Press BACK to return to the shooting menu'):
            nav.live_back(camera, FILM_SIMULATION)
            assert (_title(camera), nav.text(nav.observed(camera).focused_label)) == (SHOOTING_MENU, FILM_SIMULATION), (
                _title(camera), nav.text(nav.observed(camera).focused_label))
    nav.close_menu(camera)
    assert camera.focal_health().error == 0


@card_files(nav.DEFAULT_LOOK)
@walkthrough('Focalized UI setup and brightness on the X-T4', role='test', feature='focalized_ui')
def focalized_ui_setup(camera, guide):
    with scenario(guide, 'focalized-tabs-and-editor'):
        with guide.step(f'Press MENU/OK to open the {SHOOTING_MENU} list'):
            nav.open_menu(camera)
        with guide.step('Press LEFT to focus the tab rail'):
            nav.press(camera, 'left', lambda: nav.observed(camera).rail == 1, 'the rail')
        with guide.step(f'Choose {SET_UP}'):
            for _ in range(nav.TAB_LIMIT):
                if _title(camera) == SET_UP:
                    break
                nav.next_tab(camera, 'up')
            assert _title(camera) == SET_UP and nav.observed(camera).rail == 1, _title(camera)
        nav.to_rows(camera)

        with guide.step(f'Choose {SCREEN_SET_UP}'):
            nav.find_label(camera, SCREEN_SET_UP)
            nav.open_focused(camera, SCREEN_SET_UP)
        with guide.step(f'Choose {SCREEN_SET_UP} > {BRIGHTNESS}'):
            nav.find_label(camera, BRIGHTNESS)
        with guide.step(f'Open {BRIGHTNESS} over the live image'):
            _, seen = nav.open_slider(camera, BRIGHTNESS)
        original, original_key = seen.option_index, seen.picker_current
        other = original + 1 if original + 1 < seen.option_count else original - 1
        with guide.step(f'Press {"UP" if other > original else "DOWN"} to change {BRIGHTNESS}'):
            nav.slider_step(camera, BRIGHTNESS, other)
        with guide.step('Press MENU/OK to apply'):
            key = nav.slider_apply(camera, BRIGHTNESS)
        with guide.step(f'Confirm {BRIGHTNESS}'):
            _, seen = nav.open_slider(camera, BRIGHTNESS)
            assert (seen.option_index, seen.picker_current) == (other, key), (seen.option_index, seen.picker_current)
        with guide.step(f'Apply {BRIGHTNESS} > its original step'):
            nav.slider_step(camera, BRIGHTNESS, original)
            assert nav.slider_apply(camera, BRIGHTNESS) == original_key
        with guide.step(f'Choose {SCREEN_SET_UP} > {GUIDELINE}'):
            nav.find_label(camera, GUIDELINE)
        _every_option(camera, guide, GUIDELINE, GUIDELINES)
        with guide.step(f'Return to {SET_UP}'):
            _page_back(camera, SET_UP)

        with guide.step(f'Press LEFT to focus the {SET_UP} tab rail'):
            nav.press(camera, 'left', lambda: nav.observed(camera).rail == 1, 'the rail')
        with guide.step('Press DOWN to select the next tab'):
            nav.next_tab(camera)
            assert _title(camera) != SET_UP and nav.observed(camera).rail == 1, _title(camera)
    nav.close_menu(camera)
    assert camera.focal_health().error == 0
