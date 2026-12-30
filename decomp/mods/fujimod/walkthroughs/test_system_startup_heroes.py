"""Authoring checks only. No native runs, screenshots or option receipts."""
from contextlib import contextmanager
from io import BytesIO
import json
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

import numpy as np
from PIL import Image
import pytest

from fujimod.walkthroughs import discover
from tools.walkthroughs import docs
from tools.walkthroughs.settings_save import COMPLETED, FAILED, REVISION
from tools.walkthroughs.target import selected

MODS = Path(__file__).resolve().parents[2]
OWNERS = ('fujimod', 'menu-animations', 'digital-focal-length', 'menu-order',
          'controls', 'usb-debug')
GUIDES = {
    'fujimod/build_overlay/toggle': ('mod', 'build_overlay_item'),
    'menu-animations/animations/on': ('mod', 'menu_animations_item'),
    'digital-focal-length/hero/focal_length': ('stock', 'ui_shooting_menu_node', 0x6b),
    'usb-debug/debugging/enabled': ('mod', 'usb_debug_item'),
}


def registered():
    with selected('x70-110', (*OWNERS, 'aspect-ratio', 'focalized-ui', 'menu-theme', 'raw-teleconverter')):
        return {f'{owner}/{item.source.stem}/{item.name}': item
                for owner in OWNERS for item in discover(MODS / owner / 'walkthroughs')}


def function(name):
    return registered()[name].function


def recording_guide():
    guide = SimpleNamespace(report={}, _preparing=False)
    @contextmanager
    def step(*args, **kwargs):
        yield
    guide.step = step
    guide.fixture = step
    return guide


def test_actual_docs_and_registered_heroes_have_exactly_the_owned_cards():
    documents = docs.read([owner for owner in OWNERS if owner != 'controls'])
    menus = {}
    for _, document in documents:
        for table in document.get('feature', []) + document.get('card', []):
            for row in (table, *table.get('controls', [])):
                if 'menu' in row:
                    menus[row['menu']] = dict(parent=None, label_text=row['menu'], stock=False)
    for name, label in (('ae_af_lock_mode_item', 'AE/AF-LOCK MODE'),
                        ('ae_af_lock_button_item', 'AE/AF-LOCK BUTTON'),
                        ('scene_position_item', 'SCENE POSITION')):
        menus[name] = dict(parent='ae_af_lock_item', label_text=label, stock=False)
    _, declared = docs.check(documents, menus, target='x70-110')
    refs = set(GUIDES.values())
    cards = [card for card in declared if card['ref'] in refs]
    assert {card['ref'] for card in cards} == refs
    guides = registered()
    claims = {}
    for name, item in guides.items():
        targets = [target for target in item.hero if docs.hero_target(target)[0] in refs]
        if targets:
            assert item.role == 'hero'
            claims[name] = targets
    docs.check_heroes(cards, claims)
    assert {card['hero']: card['ref'] for card in cards} == GUIDES
    expected = {
        ('mod', 'build_overlay_item'): {'ON': 'fujimod/build_overlay/toggle', 'OFF': 'fujimod/build_overlay/toggle'},
        ('mod', 'menu_animations_item'): {'ON': 'menu-animations/animations/on', 'OFF': 'menu-animations/animations/off'},
        ('mod', 'usb_debug_item'): {'ON': 'usb-debug/debugging/enabled', 'OFF': 'usb-debug/debugging/disabled'},
    }
    for card in cards:
        assert card['option_heroes'] == expected.get(card['ref'], {})


def test_focal_hero_verifies_each_choice_with_capture_playback_and_information():
    run = function('digital-focal-length/hero/focal_length')
    guide = recording_guide()
    state = dict(choice=0, surface=None)
    checks, outputs, accepts = [], [], []
    item = dict(identity='lib-resources/qfn-stock-menu/qfn_stock_teleconverter')
    camera = SimpleNamespace(symbols={'qfn_stock_teleconverter': 100, 'x70_qfn_fn_view': 200},
        inventory=SimpleNamespace(items={100: item}),
        open_menu_item=lambda row: state.update(surface='menu'),
        open_function_picker=lambda row: state.update(surface='fn'),
        return_to_shooting=lambda: None, half_press_shutter=lambda: None, word=lambda name: 0,
        photo_store=SimpleNamespace(get=lambda path: SimpleNamespace(payload=b'actual-photo-input')))
    def press(key):
        assert key == 'menu'
        accepts.append((state['surface'], state['choice']))
    def photo():
        outputs.append(('capture', state['choice']))
        return dict(path='C:/photo.JPG', dimensions=[4896, 3264])
    def playback(photo):
        outputs.append(('playback', state['choice']))
        return photo
    def information():
        outputs.append(('information', state['choice']))
        return dict(dimensions=[4896, 3264])
    def verify(owner, index, callback):
        assert owner == 'qfn_stock_teleconverter'
        assert accepts[-1] == ('fn', index)
        assert accepts[-2] == ('fn', (index + 1) % 3)
        assert accepts[-3] == ('menu', index)
        checks.append(index)
        callback(camera, guide)
    camera.press, camera.take_photo = press, photo
    camera.enter_playback, camera.show_photo_information = playback, information
    camera.verify_option = verify
    with patch.dict(run.__globals__, assign_function=lambda camera, guide, owner: None,
                    select_choice=lambda camera, index: state.update(choice=index),
                    gl_menu_style=lambda camera: False, observe_options=lambda *args: None,
                    no_stock_menu_frames=lambda *args: guide.step(),
                    wait_saved=lambda camera, index: None,
                    applied=lambda camera, index: state['choice'] == index,
                    assert_crop=lambda payload, index, dimensions: .1):
        run(camera, guide)
    assert checks == [1, 2, 0]
    assert outputs == [(stage, index) for index in checks
                       for stage in ('capture', 'playback', 'information')]


@pytest.mark.parametrize('index', [0, 1, 2])
def test_crop_oracle_checks_independent_stock_crop_geometry(index):
    oracle = function('digital-focal-length/hero/focal_length').__globals__['assert_crop']
    pixels = np.full((3264, 4896), 32, dtype=np.uint8)
    pixels[1592:1672, 1648:3248] = 224
    pixels[1132:2132, 2408:2488] = 224
    # The existing raw-teleconverter capture oracle independently records
    # these stock windows. Do not derive the test input from the new guide.
    width, height = ((4896, 3264), (3920, 2612), (2744, 1828))[index]
    left, top = (4896 - width) // 2, (3264 - height) // 2
    image = Image.fromarray(pixels).crop((left, top, left + width, top + height))
    image = image.resize((4896, 3264), Image.Resampling.NEAREST)
    encoded = BytesIO()
    image.save(encoded, format='PNG')
    dimensions = (4896, 3264)
    assert oracle(encoded.getvalue(), index, dimensions) > 0
    with pytest.raises(AssertionError):
        oracle(encoded.getvalue(), (index + 1) % 3, dimensions)


@pytest.mark.parametrize('keys', [(0, 1), (0, 1, 2), (1, 4, 9)])
def test_grouped_page_checks_every_popup_index_against_the_stock_key(keys):
    run = function('controls/system_menu/ae_af_scene')
    helpers = run.__globals__
    guide = recording_guide()
    state = dict(staged=0, accepted=0)
    checked, seen = [], []
    stock = SimpleNamespace(pointer=lambda name: 10, row=lambda parent, key: dict(child=20),
        nodes={20: dict(rows=[dict(key=key) for key in keys])})
    item = dict(identity='menu-order/scene_position_item', label_text='SCENE POSITION')
    camera = SimpleNamespace(symbols={'scene_position_item': 100},
        inventory=SimpleNamespace(items={100: item}),
        _menu_references=lambda: SimpleNamespace(stock=stock),
        open_menu_item=lambda item: state.update(staged=state['accepted']),
        return_to_shooting=lambda: None,
        menu=lambda: dict(raw_items=[dict(value=key) for key in keys],
                          item_statuses=[0] * len(keys), selected_item=dict(value=keys[state['staged']])))
    def press(key):
        if key == 'menu':
            assert state['staged'] != state['accepted']
            state['accepted'] = state['staged']
        else:
            assert key == 'back'
    def verify(name, index, callback):
        assert state['accepted'] == index
        callback(camera, guide)
        checked.append(index)
    camera.press, camera.verify_option = press, verify
    with patch.dict(helpers, select_choice=lambda camera, keys, index: state.update(staged=index),
                    current=lambda camera, setting: keys[state['accepted']],
                    observe_options=lambda camera, guide, identity: seen.append(identity),
                    gl_menu_style=lambda camera: False):
        helpers['exercise'](camera, guide, 'scene_position_item', 0x34, 0x166)
    assert checked == [*range(1, len(keys)), 0]
    assert seen == [item['identity']] * len(keys)


@pytest.mark.parametrize('enabled', [0, 1])
def test_animation_hero_ends_after_the_stock_effect(enabled):
    run = function('menu-animations/animations/' + ('on' if enabled else 'off'))
    guide = recording_guide()
    state = dict(enabled=1, staged=1, picker=None, style=5, iso=10, entry=0, exits=0)
    styles, checked = [], []
    settings = 0x1000
    symbols = dict(Focalized_sessionPhase=1, menu_animations_enabled='enabled', animation_settings=settings,
                   instant_iso_direct_starts='entry', instant_value_list_exits='exits',
                   x70_menu_style_selected='style')
    saved = {settings + REVISION: 0, settings + COMPLETED: 0, settings + FAILED: 0}
    def open_menu(item):
        iso = type(item.menu) is int
        state.update(picker='iso' if iso else 'animations',
                     staged=state['iso'] if iso else state['enabled'])
        if iso:
            assert state['style'] == 0, 'Show stock transitions in the stock renderer'
            state['entry'] += not state['enabled']
    def press(key, **kwargs):
        if key == 'menu':
            state['enabled'] = state['staged']
            saved[settings + REVISION] += 1
        elif key == 'down':
            state['staged'] += 1
        else:
            assert key == 'back' and state['picker'] == 'iso'
            state['exits'] += not state['enabled']
    def until(direction, predicate, count):
        state['staged'] = 0 if direction == 'up' else 1
        assert predicate(dict(selected_item=dict(value=state['staged'])))
    def choose_style(camera, guide, style, **kwargs):
        styles.append(style)
        state['style'] = style
    def verify(name, index, callback):
        assert name == 'menu_animations_item' and state['enabled'] == index
        callback(camera, guide)
        checked.append(index)
    def word(address):
        address = symbols.get(address, address)
        return state[address] if isinstance(address, str) else saved[address]
    def wait_until(predicate, *args, **kwargs):
        assert not predicate(), 'A pending save must not satisfy the wait'
        saved[settings + COMPLETED] = saved[settings + REVISION]
        assert predicate(), 'The completed save must satisfy the wait'
    camera = SimpleNamespace(symbols=symbols, catalog=SimpleNamespace(firmware_id='x70-110'),
        select_menu_item=lambda item: None,
        open_menu_item=open_menu, until=until, press=press, verify_option=verify,
        return_to_shooting=lambda: None,
        word=word,
        menu=lambda: dict(selected_item=dict(value=state['staged'])),
        card_file=lambda path: json.dumps(dict(animations=dict(enabled=bool(state['enabled'])))).encode(),
        wait_until=wait_until)
    # The card's settings are loaded already in this model (fixtures.settings_loaded).
    with patch.dict(run.__globals__, choose_style=choose_style, reopen=lambda *args, **kwargs: None,
                    settings_loaded=lambda *args, **kwargs: None):
        run(camera, guide)
    assert checked == [enabled]
    assert styles == [0] and state['style'] == 0
    assert state['entry'] == 2 * (not enabled)
    assert state['exits'] == (not enabled)


@pytest.mark.parametrize('index', [0, 1])
def test_usb_heroes_change_choice_before_verifying_actual_enumeration(index):
    run = function('usb-debug/debugging/' + ('enabled' if index else 'disabled'))
    helpers = run.__globals__
    guide = recording_guide()
    choices, enumerated = [], []
    camera = SimpleNamespace(symbols={'usb_debug_item': 100}, catalog=SimpleNamespace(firmware_id='x70-110'),
        inventory=SimpleNamespace(items={100: dict(choice_capacity=2)}), return_to_shooting=lambda: None)
    def enumerate_usb(camera, guide, choice):
        assert choices[-1] == choice
        enumerated.append(choice)
        guide.report['usb_device_descriptors'] = [dict(product=0xff80 if choice else 1)]
    def verify(name, choice, callback):
        assert name == 'usb_debug_item' and choice == index
        callback(camera, guide)
    camera.verify_option = verify
    with patch.dict(helpers, _disconnect=lambda *args: None,
                    _choose=lambda camera, guide, choice: choices.append(choice),
                    _cfg=lambda camera: choices[-1], _enumerate=enumerate_usb):
        run(camera, guide)
    assert choices == [1 - index, index]
    assert enumerated == [index]
