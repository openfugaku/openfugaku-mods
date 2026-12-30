"""MATTE on the stock-menu bodies: the X-E2S 1.11 and X-E2 4.11 draw MATTE
as a shooting-menu row after IMAGE QUALITY. The page, colors,
borders, output ratio, persisted settings and the photograph's unchanged inset
are checked against the body's own still size. The X70 guides in basic.py
remain the Focalized UI and shaped-window set."""
import sys

import numpy as np

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import (
    assert_playback, select_choice, wait_for_choice_close)
from tools.walkthroughs.navigation import select_value

from . import basic

PAGE_ITEM = 'matte_item'
ENABLED_ITEM = 'matte_enabled_item'
COLOR_ITEM = 'matte_color_item'
BORDER_ITEM = 'matte_border_item'
SHRINK_ITEM = 'matte_shrink_item'
RATIO_ITEM = 'matte_ratio_item'

ROW_LABELS = {ENABLED_ITEM: 'MATTE', COLOR_ITEM: 'MATTE COLOR',
              BORDER_ITEM: 'BORDER SIZE', SHRINK_ITEM: 'SHRINK TO FIT',
              RATIO_ITEM: 'MATTE ASPECT RATIO'}

MODES = {'OFF': 0, 'ON': 1}
COLOR_VALUES = {'WHITE': 0, 'BLACK': 1, '50% GRAY': 2}
BORDER_OPTIONS = {label: index for index, label in enumerate(
    ('8 PX', '64 PX', '128 PX', '5%', '10%', '25%'))}


def _surface(camera, guide, source):
    """The basic.py light field with its dark cross scaled to this body."""
    width, height = source
    rgb = np.full((height, width, 3), 140, np.uint8)
    rgb[height * 1200 // 3264:height * 1260 // 3264,
        width * 600 // 4896:width * 4300 // 4896] = 35
    rgb[height * 300 // 3264:height * 2900 // 3264,
        width * 2400 // 4896:width * 2460 // 4896] = 35
    with guide.fixture('A flat field with a dark cross'):
        camera.set_scene_rgb(width, height, rgb.tobytes())


def _shot(camera, guide, label):
    return basic._shot(camera, guide, label)


def _matte(shot, color, border, source, ratio=None):
    return basic._check_matte(shot, color, border, ratio=ratio, source=source)


def _shrunk(shot, color, border, source, ratio=None):
    return basic._check_matte(shot, color, border, ratio=ratio, source=source, shrink=True)


def _inset(shot, plain, geometry, source):
    basic._check_inset(shot, plain, geometry, source=source)


def _fits(label, source):
    """Whether this border's untrimmed canvas stays inside the encoder class
    the stock panorama proves; the page grays the rest."""
    width, height = basic._expected_canvas(label, source=source)
    return width * height <= basic.ENVELOPE


def _manual_focus(camera):
    """The X-E2S and X-E2 fixtures have no focus-switch contact; the declared
    focus-mode word is the one their stock capture reads."""
    focus = camera.catalog.data['observation']['photos']['focus']
    camera.board.write_memory(focus['address'], (0).to_bytes(4, 'little'))
    assert camera.word(focus['address']) in focus['modes']['mf']


def _select_matte(camera, quality_key):
    """Highlight MATTE in SHOOTING MENU and prove it follows IMAGE QUALITY."""
    camera.shooting_menu()
    camera.select_menu_item(PAGE_ITEM)
    menu = camera.menu()
    visible = [row['index'] for row, status in
               zip(menu['raw_items'], menu['item_statuses']) if status != 3]
    here = visible.index(menu['cursor'])
    assert here and menu['raw_items'][visible[here - 1]]['value'] == quality_key, (
        here, [(row['index'], hex(row['value'])) for row in menu['raw_items']
               if row['value'] == quality_key])


def _item_key(camera, name):
    return camera.inventory.items[camera.symbols[name]]['key']


def _open_page(camera, quality_key):
    """Open SHOOTING MENU > MATTE from wherever the menu is."""
    _select_matte(camera, quality_key)
    before = camera.menu()['pointer']
    camera.press('menu')
    camera.wait_until(lambda: camera.menu()['pointer'] != before,
                      'the MATTE page opens', seconds=10)


def _choose(camera, guide, quality_key, row, position, label):
    """Focus one MATTE page row, choose a value and return to shooting."""
    with guide.step(f'Choose {ROW_LABELS.get(row, row)}'):
        _open_page(camera, quality_key)
        select_value(camera, _item_key(camera, row))
    camera.press('menu')
    with guide.step(f'Choose {label}'):
        option = camera.menu()['raw_items'][position]
        select_choice(camera, option['value'])
    camera.press('menu')
    wait_for_choice_close(camera)
    camera.return_to_shooting()


def _install(name, source, quality_key):
    caller = sys._getframe(1).f_globals['__name__']

    def bind(function):
        function.walkthrough_module = caller
        function.walkthrough_factory = True
        return function

    @bind
    @still_capture_inputs
    @walkthrough(f'Show MATTE on the {name}', role='test', feature='matte')
    def page(camera, guide):
        camera.prepare_still_capture()
        _manual_focus(camera)
        _surface(camera, guide, source)
        camera.return_to_shooting()
        with guide.step('Find MATTE after IMAGE QUALITY'):
            _select_matte(camera, quality_key)
        with guide.step('Open MATTE'):
            camera.press('menu')
        for item in (ENABLED_ITEM, COLOR_ITEM, BORDER_ITEM, SHRINK_ITEM, RATIO_ITEM):
            with guide.step(f'Choose {ROW_LABELS[item]}'):
                select_value(camera, _item_key(camera, item))
        with guide.step('Close MATTE'):
            camera.press('back')
        camera.return_to_shooting()

    @bind
    @walkthrough(f'Record a 5% white matte on the {name}', start_from=page, role='test',
                 feature='matte')
    def white(camera, guide):
        plain = _shot(camera, guide, 'View the photograph without a matte')
        assert plain['pixels'].shape[:2] == source[::-1], (plain['pixels'].shape, source)
        _choose(camera, guide, quality_key, ENABLED_ITEM, MODES['ON'], 'ON')
        shot = _shot(camera, guide, 'View the photograph with a 5% white matte')
        geometry = _matte(shot, 'WHITE', '5%', source)
        _inset(shot, plain, geometry, source)
        with guide.step('View the matte in playback'):
            camera.enter_playback(shot['photo'])
            assert_playback(camera, shot['photo'], (geometry['width'], geometry['height']))
        camera.tap_physical('playback_button')
        camera.return_to_shooting()
        assert camera.word('Matte_shots') >= 1
        assert (camera.word('Matte_lastWidth'), camera.word('Matte_lastHeight')) == \
            (geometry['width'], geometry['height'])
        camera.wait_until(lambda: basic._saved(camera, enabled='on'), 'MATTE ON saved', seconds=10)

    @bind
    @walkthrough(f'Choose the matte color on the {name}', start_from=white, role='test',
                 feature='matte')
    def color(camera, guide):
        for label in ('BLACK', '50% GRAY', 'WHITE'):
            _choose(camera, guide, quality_key, COLOR_ITEM, COLOR_VALUES[label], label)
            shot = _shot(camera, guide, f'View the photograph with a {label} matte')
            _matte(shot, label, '5%', source)
            camera.wait_until(lambda: basic._saved(camera, enabled='on',
                                                   color=basic.STORED_COLOR[label]),
                              f'MATTE COLOR {label} saved', seconds=10)

    @bind
    @walkthrough(f'Choose the matte border size on the {name}', start_from=color, role='test',
                 feature='matte')
    def border(camera, guide):
        # SHRINK TO FIT OFF offers only the canvases the panorama class holds.
        for label in reversed([label for label in basic.BORDERS if _fits(label, source)]):
            _choose(camera, guide, quality_key, BORDER_ITEM, BORDER_OPTIONS[label], label)
            shot = _shot(camera, guide, f'View the photograph with a {label} border')
            _matte(shot, 'WHITE', label, source)
            camera.wait_until(lambda: basic._saved(camera, enabled='on',
                                                  border=basic.STORED_BORDER[label]),
                              f'BORDER SIZE {label} saved', seconds=10)

    @bind
    @walkthrough(f'Shrink a large matte to fit on the {name}', start_from=white, role='test',
                 feature='matte')
    def fit(camera, guide):
        # SHRINK TO FIT scales every border into the shot's own pixel count.
        _choose(camera, guide, quality_key, SHRINK_ITEM, MODES['ON'], 'ON')
        for label in reversed(basic.BORDERS):
            _choose(camera, guide, quality_key, BORDER_ITEM, BORDER_OPTIONS[label], label)
            shot = _shot(camera, guide, f'View the photograph with a {label} border and FIT')
            _shrunk(shot, 'WHITE', label, source)
            camera.wait_until(lambda: basic._saved(camera, enabled='on',
                                                  border=basic.STORED_BORDER[label],
                                                  shrink='on'),
                              f'BORDER SIZE {label} with FIT saved', seconds=10)
        _choose(camera, guide, quality_key, SHRINK_ITEM, MODES['OFF'], 'OFF')

    @bind
    @walkthrough(f'Give the matte an output aspect ratio on the {name}', start_from=white,
                 role='test', feature='matte')
    def ratio(camera, guide):
        _choose(camera, guide, quality_key, SHRINK_ITEM, MODES['ON'], 'ON')
        _choose(camera, guide, quality_key, RATIO_ITEM, basic.RATIO_16_9, '16:9')
        shot = _shot(camera, guide, 'View the photograph on a 16:9 matte')
        _shrunk(shot, 'WHITE', '5%', source, ratio=(16, 9))
        camera.wait_until(lambda: basic._saved(camera, enabled='on', shrink='on',
                                               ratio={'width': 16, 'height': 9}),
                          'MATTE ASPECT RATIO saved', seconds=10)
        _choose(camera, guide, quality_key, RATIO_ITEM, MODES['OFF'], 'OFF')
        _shot(camera, guide, 'View the photograph with the matte ratio OFF')

    @bind
    @walkthrough(f'Turn MATTE off on the {name}', start_from=white, role='test', feature='matte')
    def off(camera, guide):
        shots = camera.word('Matte_shots')
        _choose(camera, guide, quality_key, ENABLED_ITEM, MODES['OFF'], 'OFF')
        shot = _shot(camera, guide, 'View the photograph with MATTE OFF')
        assert shot['pixels'].shape[:2] == source[::-1], (shot['pixels'].shape, source)
        assert camera.word('Matte_shots') == shots
        camera.wait_until(lambda: basic._saved(camera), 'MATTE OFF saved', seconds=10)

    return page, white, color, border, fit, ratio, off
