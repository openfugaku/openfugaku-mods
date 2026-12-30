"""Native menu-only evidence: a test catalog, not the stock photometry action.

Keep all eleven stock BUTTON/DIAL rows, skip a heading, stage/keep/restore a direct
catalog, open one context-dependent page from two controls, and refuse oversized
live catalogs. No camera action or physical action-permission claim.
"""
import importlib
import json
from pathlib import Path

import pytest

from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods

camera_helpers = importlib.import_module('decomp.mods.lib.menu.xpp.tests.xt20_camera')
pytestmark = pytest.mark.timeout(1800, method='thread')


def state(cam):
    node = cam.stock['menu_node']
    return tuple(cam.word(node + n) for n in (0, 8, 16, 0x850))


def step(cam, key):
    before = state(cam)
    code = {'EXE_M': 1, 'UP': 2, 'DOWN': 3, 'LEFT': 4, 'RIGHT': 5, 'DISP_B': 9}[key]
    press = word(cam, 'test_key_presses', code)
    repeat = word(cam, 'test_key_repeats', code)
    release = word(cam, 'test_key_releases', code)
    # Hold the physical input until PRESS is actually observed, then release it.
    # This avoids both the dropped 9M taps and the repeating 11M holds observed
    # on this same build; no cursor or event phase is injected.
    cam.press(key, hold=30_000_000,
              held_until=lambda: word(cam, 'test_key_presses', code) > press,
              until=lambda: word(cam, 'test_key_releases', code) > release)
    assert (word(cam, 'test_key_presses', code), word(cam, 'test_key_repeats', code),
            word(cam, 'test_key_releases', code)) == (
        press + 1, repeat, release + 1), (key, before, state(cam))
    print('key', key, 'before', before, 'after', state(cam), 'phases 1/0/1', flush=True)


def go(cam, table, row):
    seen = set()
    attempts = max(20, state(cam)[2] + 1)
    for _ in range(attempts):
        current, cursor, _, _ = state(cam)
        if current == table and cursor == row:
            return
        assert (current, cursor) not in seen, ('navigation cycle', state(cam), hex(table), row)
        seen.add((current, cursor))
        step(cam, 'UP' if cursor > row else 'DOWN')
    raise AssertionError((state(cam), hex(table), row))


def word(cam, name, index=0):
    return cam.word(cam.symbols[name] + 4 * index)


def leave(cam):
    for _ in range(8):
        if not state(cam)[3] & 0xff:
            return
        step(cam, 'DISP_B')
    raise AssertionError(state(cam))


def open_buttons(cam):
    step(cam, 'EXE_M')
    step(cam, 'LEFT')
    go(cam, cam.stock['recmenu_tab_table'], 5)
    step(cam, 'RIGHT')
    go(cam, cam.stock['setup_table'], 3)
    step(cam, 'RIGHT')
    assert state(cam)[0] == cam.stock['setup_button_table'] and state(cam)[2] == 15
