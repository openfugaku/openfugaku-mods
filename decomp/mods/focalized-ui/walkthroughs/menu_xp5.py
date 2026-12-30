"""Moves in Focal's menu on an X-Processor 5 body, by native input, for the guides of pages inside it.

The guides read what the menu publishes of itself (tools/focalized_ui/observation.py); no label or tab order of
one body is written here. Opening, closing and a key with its wait are the X-Processor 5 release guides' own
(../xp5/walkthroughs/hero.py). This module holds no guide.
"""
import re

from decomp.mods.focalized_ui.xp5.walkthroughs.hero import _close, _open, _press, _wait as _wait_page
from tools.focalized_ui.observation import shown_texts

ROW_LIMIT = 64


def _to_rail(camera, seen):
    return seen if seen.rail else _press(camera, 'left', 'focus on the tabs', lambda seen: seen.rail)


def _tabs(camera, seen):
    """Focus each tab the keys reach once, from the first; yields its publication with focus on the rail. Like
    stock's, the rail passes over a dimmed tab (an empty MY MENU)."""
    def step(key):
        camera.press(key, capture=False)
        return _wait_page(camera, 'focus on the tabs', lambda seen: seen.rail)

    seen = _to_rail(camera, seen)
    for _ in range(seen.tab_count):
        if seen.tab == 0:
            break
        seen = step('up')
    assert seen.tab == 0, 'UP does not reach the first tab'
    visited = []
    while seen.tab not in visited:
        visited.append(seen.tab)
        yield seen
        seen = step('down')


def _named(focused, label):
    """Whether a row's text is `label`, without the pictures of stock's font it may begin with."""
    return re.sub('^[\ue000-\uf8ff ]+', '', focused) == label


def _to_label(camera, seen, label):
    """Focus the row named `label` of the page shown."""
    first = shown_texts(seen)['focused_label']
    for _ in range(ROW_LIMIT):
        focused = shown_texts(seen)['focused_label']
        if _named(focused, label):
            return seen
        seen = _press(camera, 'down', 'the next row', lambda seen: shown_texts(seen)['focused_label'] != focused)
        if shown_texts(seen)['focused_label'] == first:
            break
    raise AssertionError(f'no {label} row on {shown_texts(seen)["title"]}')


def _step_option(camera, key):
    """Open the focused row's options and focus the next one; returns its publication."""
    seen = _press(camera, 'ok', 'the options', lambda seen: seen.picker)
    option = seen.option_index
    return _press(camera, key, 'another option', lambda seen: seen.option_index != option)
