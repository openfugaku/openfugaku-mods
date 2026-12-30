"""Native shutter exit from X-T20 full menu pages and their popup controls."""
import json
from collections import deque
from pathlib import Path

import pytest

from decomp.tools import mod_ninja, mod_menu_manifest_xpp
from decomp.mods.lib.menu.xpp.tests.xt20_menu import cursor, menu_state
from decomp.mods.lib.menu.xpp.tests.test_iq_pages import RELEASE, label_rows, rows
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR
from tools import firmware_registry as registry
from tools import verify_sd_boot_v1_xpp_emulator as verify
from tools.sd_boot import xpp_availability, xpp_mods
from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, FIRMWARE, POLL_COUNTER, available
from tools import stock_facts

CAP9 = (*RELEASE, 'bug-report')
CAP10 = (*CAP9, 'film-editor', 'movie-film', 'monochromatic-color', 'desqueeze-jpeg')
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
TABLE_SIZE = 28
REC, PLAY, SETUP_REC, SETUP_PLAY = 3, 4, 5, 6
CLOSED_REC_SCENE = 0x402b     # normal LCD shooting scene, measured on the stock card
FOCAL_REC_SCENE = 0x4005       # pre-change cap10 Focal trace from the COLOR CHROME popup
GENERATED_PAGE_SCENE = 0x4125  # the stock renderer used by generated full pages


def request_for(*mods):
    return mod_ninja.Request(tuple(xpp_availability.build_directory(name, FIRMWARE) for name in mods),
                             target=FIRMWARE, mode='image')


SMALL_BUILD = mod_ninja.Request((Path(__file__).with_name('iq_pages_test'),), target=FIRMWARE, mode='image')
CAP9_BUILD = request_for(*CAP9)
CAP10_BUILD = request_for(*CAP10)
RELEASE_PRESETS = [
    pytest.param(('cap9-native', CAP9_BUILD), marks=pytest.mark.ninja_build(CAP9_BUILD), id='cap9-native'),
    pytest.param(('cap10-native', CAP10_BUILD), marks=pytest.mark.ninja_build(CAP10_BUILD), id='cap10-native'),
    pytest.param(('cap10-focal', CAP10_BUILD), marks=pytest.mark.ninja_build(CAP10_BUILD), id='cap10-focal'),
]


@pytest.fixture(scope='function')
def menu_camera(request):
    if reason := available():
        pytest.skip(reason)
    target = xpp_mods.load_target(FIRMWARE)
    stock = target['symbols']
    preset, build_request = request.param
    if build_request is None:
        image = xpp_mods.stock_image(FIRMWARE)
        symbols = {}
        inventory = None
    else:
        build = mod_ninja.build(build_request)
        manifest = json.loads((build / 'manifest.json').read_text())
        assert all(row['available'] for row in manifest['availability']), manifest['availability']
        symbols = manifest['symbols']
        image = xpp_mods.ffboot_image(FIRMWARE, build)
        items = json.loads((build / 'menu-manifest.json').read_text())['items']
        contract = mod_menu_manifest_xpp.Image((build / 'mods.elf').read_bytes()).contract()
        inventory = (contract, {item['address']: item for item in items})

    hidden = [110] if preset in ('cap9-native', 'cap10-native') else []
    card_files = {
        SETTINGS: json.dumps({
            'mods': {'hidden': hidden},
            'halation': {'strength': 'off'},
            'controls': {'dial': {'version': 3, 'drive_dial': {'action': 'drive'}}},
        }).encode(),
        'FUJIMOD/RECIPES/EXIT.JSN': b'{"name":"Shutter Test","film_simulation":"Provia","dynamic_range":"dr100"}',
    }
    board, options, result = verify.ready_board(FIRMWARE, image, 600_000_000, card_files=card_files)
    try:
        assert result['failure'] is None and result['rec_reached_at'] is not None, result
        facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
        camera = Camera(board, facts, options['xpp_adc']['samples'])
        camera.symbols = {key: int(value, 0) for key, value in (stock | symbols).items()}
        capacity = target['menu_layout']['capacity']
        camera.label_count = capacity['entries'] + capacity['value_pool'] + 2 * capacity['pages']
        camera.preset = preset
        camera.inventory = inventory
        camera.focus_manual()
        camera.run(400_000_000)
        assert scene(camera) == CLOSED_REC_SCENE
        yield camera
    finally:
        board.close()


def word(camera, symbol):
    return camera.word(camera.symbols[symbol])


def scene(camera):
    return word(camera, 'ui_screen_request') & 0xffff


def mode(camera):
    return word(camera, 'ui_mode') & 0xff


def menu_open(camera):
    return word(camera, 'menu_open') & 0xff


def focal_active(camera):
    probe = camera.symbols.get('FM_XppFocal_probe')
    return camera.word(probe + 12) if probe else 0


def rec_scenes(camera):
    if camera.preset == 'cap10-focal':
        return CLOSED_REC_SCENE, FOCAL_REC_SCENE
    return (CLOSED_REC_SCENE,)


def wait_for(camera, predicate, label, limit=45):
    for _ in range(limit):
        if predicate():
            return
        camera.run(10_000_000)
    raise AssertionError((label, mode(camera), hex(scene(camera)), menu_state(camera)))


def navigate(camera, key, changed=None):
    if changed is None:
        before = menu_state(camera)
        changed = lambda: menu_state(camera) != before
    if key in ('UP', 'DOWN') and (not focal_active(camera) or mode(camera) != REC):
        camera.press(key, hold=30_000_000, held_until=changed, until=changed)
    else:
        camera.press(key, hold=15_000_000, after=150_000_000, until=changed)
    wait_for(camera, changed, key)


def select_row(camera, table, row):
    seen = set()
    while cursor(camera) != row:
        current = cursor(camera)
        assert word(camera, 'menu_node') == table and current not in seen, (hex(table), row, seen)
        seen.add(current)
        changed = None
        if focal_active(camera):
            if table == TAB_BAR or (len(seen) == 1 and mode(camera) != REC):
                # Stock may refuse keys while rendering a tab or a native SET UP page.
                camera.run(100_000_000)
            if table == TAB_BAR or mode(camera) != REC:
                changed = lambda: cursor(camera) != current or word(camera, 'menu_node') != table
        navigate(camera, 'UP' if current > row else 'DOWN', changed)
    assert word(camera, 'menu_node') == table


def descend(camera, selector, *, choose='RIGHT'):
    table = word(camera, 'menu_node')
    if selector is None:
        row = cursor(camera)
    elif isinstance(selector, str):
        labels = label_rows(camera, table)
        assert selector in labels, (selector, labels)
        row = labels.index(selector)
    else:
        row, = [index for index, (_, child) in enumerate(rows(camera, table)) if child == selector]
    select_row(camera, table, row)
    if table == TAB_BAR and focal_active(camera):
        camera.run(100_000_000)
    navigate(camera, choose)
    opened = word(camera, 'menu_node')
    assert opened != table, (selector, hex(table))
    return opened


def enter_tab(camera, table):
    if word(camera, 'menu_node') == table:
        return
    if word(camera, 'menu_node') != TAB_BAR:
        navigate(camera, 'LEFT')
    assert word(camera, 'menu_node') == TAB_BAR
    descend(camera, table)


def shooting_tab(camera):
    return camera.facts['menu_tree']['value']['nodes']['48']['address']


def enter_playback_setup(camera):
    if menu_open(camera):
        scenes = rec_scenes(camera)
        last_mode, opened, last_scene = shutter(camera, expected_scenes=scenes)[-1]
        assert (last_mode, opened) == (REC, 0) and last_scene in scenes
    camera.press('K_PLAY', hold=30_000_000, after=400_000_000)
    wait_for(camera, lambda: mode(camera) == PLAY, 'PLAY mode')
    navigate(camera, 'EXE_M')
    if mode(camera) != SETUP_PLAY:
        if word(camera, 'menu_node') != camera.facts['menu_tree']['value']['nodes']['1']['address']:
            navigate(camera, 'LEFT')
        # The native playback rail uses a separate SET UP table with the same children.
        setup, = [child for key, child in rows(camera, word(camera, 'menu_node')) if key == 0xc6]
        descend(camera, setup)
    wait_for(camera, lambda: mode(camera) == SETUP_PLAY, 'SETUP_PLAY mode')


def shutter(camera, full=False, expected_scenes=(CLOSED_REC_SCENE,)):
    """Move S1 and, for a full press, S2 along their scanner GPIO lines."""
    samples = []
    gpio = camera.board.native.xpp_gpio_input

    def run(instructions):
        for _ in range(instructions // 5_000_000):
            sample = (mode(camera), menu_open(camera), scene(camera))
            if not samples or samples[-1] != sample:
                samples.append(sample)
            camera.run(5_000_000)

    gpio('gpio', 0, 0, False)
    camera.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
    try:
        run(25_000_000)
        if full:
            gpio('gpio', 0, 1, False)
        run(25_000_000)
    finally:
        if full:
            gpio('gpio', 0, 1, True)
        gpio('gpio', 0, 0, True)
        camera.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
    for _ in range(20):
        run(20_000_000)
        if mode(camera) == REC and not menu_open(camera) and scene(camera) in expected_scenes:
            break
    samples.append((mode(camera), menu_open(camera), scene(camera)))
    return samples


def check_exit(camera, path, *, full=False, verify_closed=None, expected_tab=None,
               expected_scene=None):
    table = word(camera, 'menu_node')
    start_mode = mode(camera)
    depth = word(camera, 'menu_rec_depth')
    assert menu_open(camera), (path, hex(table))
    if start_mode == REC and focal_active(camera) and camera.word(table) & 0xff == 0x4b:
        wait_for(camera, lambda: scene(camera) == GENERATED_PAGE_SCENE, 'generated page on LCD')
    sequence = camera.frame[0]
    scenes = (expected_scene,) if expected_scene is not None else rec_scenes(camera)
    trace = shutter(camera, full, scenes)
    assert trace[-1][:2] == (REC, 0) and trace[-1][2] in scenes, (path, trace)
    if full and 'xpp_menu_key_flags' in camera.symbols:
        # X-T20 scanner event 8 is S2. Its release proves the stock UI queue saw it.
        s2_flags = camera.symbols['xpp_menu_key_flags'] + 8 * 4
        wait_for(camera, lambda: camera.word(s2_flags) & 0xc00 == 0x800, 'S2 release')
    modes = [trace[0][0]]
    for current, _, _ in trace[1:]:
        if current != modes[-1]:
            modes.append(current)
    assert modes == ([REC] if start_mode == REC else [start_mode, REC]), (path, trace)
    wait_for(camera, lambda: not focal_active(camera), 'Focal closes after S1', limit=100)
    wait_for(camera, lambda: camera.frame[0] != sequence, 'new LCD frame after S1')
    assert not menu_open(camera) and scene(camera) in scenes, (path, trace)
    if verify_closed:
        verify_closed()

    # The camera must take this first MENU press. A retry would hide stuck input.
    navigate(camera, 'EXE_M')
    reopened = word(camera, 'menu_node')
    expected_tab = expected_tab or camera.symbols['recmenu_image_table']
    assert reopened == expected_tab and word(camera, 'menu_rec_depth') == 2, (path, trace, hex(reopened))
    print(f'{camera.preset}: {path}, depth {depth}, modes {modes}, REC scene {trace[-1][2]:#x}, '
          f'reopened {reopened:#x}', flush=True)


@pytest.mark.slow
@pytest.mark.parametrize('menu_camera', [('stock', None)], indirect=True)
def test_stock_shutter_exit(menu_camera):
    camera = menu_camera
    navigate(camera, 'EXE_M')
    descend(camera, camera.symbols['recmenu_pixel_table'])
    check_exit(camera, 'stock I.Q. image-size popup')
    enter_tab(camera, camera.symbols['setup_table'])
    descend(camera, camera.symbols['setup_base_table'])
    check_exit(camera, 'stock SET UP > USER SETTING')
    enter_tab(camera, shooting_tab(camera))
    check_exit(camera, 'stock SHOOTING SETTING', expected_tab=shooting_tab(camera))
    enter_tab(camera, camera.symbols['recmenu_image_table'])
    descend(camera, camera.symbols['recmenu_pixel_table'])
    check_exit(camera, 'stock I.Q. image-size popup, S2', full=True)
    enter_playback_setup(camera)
    descend(camera, camera.symbols['setup_base_table'])
    check_exit(camera, 'stock PLAY > SET UP > USER SETTING')


@pytest.mark.slow
@pytest.mark.ninja_build(SMALL_BUILD)
@pytest.mark.parametrize('menu_camera', [('fixture', SMALL_BUILD)], indirect=True)
def test_generated_list_shutter_exit(menu_camera):
    camera = menu_camera
    navigate(camera, 'EXE_M')
    for path in (('TEST ROOT',), ('TEST ROOT', 'TEST SHARED'),
                 ('TEST ROOT', 'TEST SHARED', 'TEST CHILD')):
        for selector in path:
            descend(camera, selector)
        check_exit(camera, ' > '.join(path))


def page_inventory(camera):
    contract, items = camera.inventory
    pages = {
        camera.word(contract['pages'] + 4 * slot): camera.symbols['xpp_menu_pages'] + TABLE_SIZE * slot
        for slot in range(camera.word(contract['page_count']))
    }
    declared = {table: items[item]['identity'] if item in items else f'layout page {table:#x}'
                for item, table in pages.items()}
    captions = camera.symbols['FM_Menu_pageCaptions']
    aliases = {captions + table - camera.symbols['xpp_menu_pages']: table for table in declared}
    options = camera.symbols['xpp_menu_setup_options']
    first = camera.word(contract['first_item'])
    for entry in range(first, camera.word(contract['entries'])):
        item = items[camera.word(contract['items'] + 4 * (entry - first))]
        if item['open_page'] in pages:
            aliases[options + TABLE_SIZE * entry] = pages[item['open_page']]
    return declared, aliases


def page_children(camera, declared, aliases):
    """Read registrations through the native table currently being navigated."""
    node = camera.symbols['menu_node']
    table = word(camera, 'menu_node')
    states = camera.board.read_physical(node + 32, camera.word(node + 24))
    labels = label_rows(camera, table)
    for index, (_, child) in enumerate(rows(camera, table)):
        if index >= len(states) or states[index] in (2, 3):
            continue
        page = aliases.get(child, child)
        if page in declared:
            label = labels[index]
            assert label and labels.count(label) == 1, (hex(table), labels, index)
            yield label, page


def open_path(camera, path):
    enter_tab(camera, path[0])
    for selector in path[1:]:
        descend(camera, selector)


def walk_registered_pages(camera, root, expected_tab):
    """Follow enabled full-page rows and native aliases after every exit."""
    declared, aliases = page_inventory(camera)
    open_path(camera, root)
    pending = deque(((*root, label), page) for label, page in page_children(camera, declared, aliases))
    current_path = root
    tested = set()
    while pending:
        path, page = pending.popleft()
        position = (page, len(path))
        if position in tested:
            continue
        tested.add(position)
        if path[:-1] != current_path:
            open_path(camera, path[:-1])
        assert descend(camera, path[-1]) == page, (path, declared[page])
        pending.extend(((*path, label), child) for label, child in page_children(camera, declared, aliases))
        check_exit(camera, ' > '.join(path[len(root):]), expected_tab=expected_tab)
        current_path = (expected_tab,)
        yield declared[page], path


def check_saved_page_value(camera):
    for selector in ('FILM EFFECT', 'HALATION', 'HALATION'):
        descend(camera, selector)
    popup = word(camera, 'menu_node')
    assert camera.word(popup) >> 16 != 6
    select_row(camera, popup, 1)
    navigate(camera, 'EXE_M')
    assert word(camera, 'halation_strength') == 1

    def saved():
        if word(camera, 'FM_cardioActive'):
            return False
        document = json.loads(bytes(camera.board.native.card_read('sd', SETTINGS)))
        return document['halation']['strength'] == 'weak'

    check_exit(camera, 'FILM EFFECT > HALATION with a committed value',
               verify_closed=lambda: wait_for(camera, saved, 'HALATION value saved after S1', limit=100))
    assert word(camera, 'halation_strength') == 1


def check_dynamic_pages(camera):
    manage = camera.symbols['recmenu_edit_custom_table']
    recipe = (manage, 'MY RECIPES', 'Shutter Test')
    # Slot order in recipes/xpp/menu.c's xpp_menu_dynamic_pages registration.
    paths = [
        ((manage,), 0), ((manage, 'SHOW/HIDE RECIPES'), 1), (('LOAD RECIPE',), 2),
        (recipe, 3), ((*recipe, ('SAVE CAMERA SETTINGS', 'EXE_M')), 4),
        ((*recipe, 'PIN TO'), 5), ((*recipe, 'DYNAMIC RANGE'), 6),
        ((manage, 'SETTING CONTROL'), 7), ((manage, 'SETTING CONTROL', None), 8),
        ((manage, 'FAVORITES'), 9),
    ]
    recipe_pages = word(camera, 'xpp_menu_dynamic_page_count')
    assert {slot for _, slot in paths} == set(range(recipe_pages))
    if 'FM_FilmEditor_pageCount' in camera.symbols:
        assert word(camera, 'FM_FilmEditor_pageCount') == 2
        paths.extend(((('FILM EDITOR',), recipe_pages), (('FILM EDITOR', 'NEW FILM'), recipe_pages + 1)))
    for path, slot in paths:
        table = 0
        for selector in path:
            label, key = selector if isinstance(selector, tuple) else (selector, 'RIGHT')
            table = descend(camera, label, choose=key)
        start = camera.symbols['xpp_menu_dynamic_tables']
        assert table == start + slot * TABLE_SIZE, (path, hex(table), slot)
        check_exit(camera, str(path))


def check_disposable_pages(camera):
    left = camera.symbols['disposable'] + 8     # struct roll's exposures left (disposable/roll.h)
    enter_tab(camera, shooting_tab(camera))
    descend(camera, 'DISPOSABLE')
    check_exit(camera, 'DISPOSABLE', expected_tab=shooting_tab(camera))
    enter_tab(camera, shooting_tab(camera))
    table = descend(camera, 'DISPOSABLE')
    select_row(camera, table, label_rows(camera, table).index('START NEW ROLL'))
    navigate(camera, 'EXE_M', lambda: camera.word(left) == 24)
    check_exit(camera, 'DISPOSABLE with a roll', expected_tab=shooting_tab(camera))
    enter_tab(camera, shooting_tab(camera))
    descend(camera, 'DISPOSABLE')
    descend(camera, 'END ROLL & RESET')
    check_exit(camera, 'DISPOSABLE > END ROLL & RESET', expected_tab=shooting_tab(camera))


def open_release_iq(camera):
    if not menu_open(camera):
        navigate(camera, 'EXE_M')
    if camera.preset.endswith('-focal'):
        wait_for(camera, lambda: focal_active(camera), 'Focal opens over the I.Q. list')
    else:
        assert not focal_active(camera)
    enter_tab(camera, camera.symbols['recmenu_image_table'])


@pytest.mark.slow
@pytest.mark.parametrize('menu_camera', RELEASE_PRESETS, indirect=True)
def test_release_shutter_smoke(menu_camera):
    camera = menu_camera
    open_release_iq(camera)
    descend(camera, 'FILM EFFECT')
    check_exit(camera, 'FILM EFFECT')


@pytest.mark.slow
@pytest.mark.parametrize('menu_camera', RELEASE_PRESETS, indirect=True)
def test_release_shutter_exit(menu_camera):
    camera = menu_camera
    open_release_iq(camera)
    descend(camera, 'COLOR CHROME EFFECT')
    expected_scene = FOCAL_REC_SCENE if camera.preset == 'cap10-focal' else CLOSED_REC_SCENE
    check_exit(camera, 'COLOR CHROME EFFECT popup', expected_scene=expected_scene)
    check_saved_page_value(camera)


@pytest.mark.slow
@pytest.mark.parametrize('menu_camera', RELEASE_PRESETS, indirect=True)
def test_release_fullpress(menu_camera):
    camera = menu_camera
    open_release_iq(camera)
    descend(camera, 'FILM EFFECT')
    camera.run(300_000_000)  # let the native full page finish drawing before S1 and S2
    expected_scene = FOCAL_REC_SCENE if camera.preset == 'cap10-focal' else CLOSED_REC_SCENE
    check_exit(camera, 'FILM EFFECT, S2', full=True, expected_scene=expected_scene)


@pytest.mark.slow
@pytest.mark.parametrize('menu_camera', RELEASE_PRESETS, indirect=True)
def test_registered_page_shutter_exit(menu_camera):
    camera = menu_camera
    open_release_iq(camera)
    iq = camera.symbols['recmenu_image_table']
    setup = camera.symbols['setup_table']
    afmf = camera.facts['menu_tree']['value']['nodes']['47']['address']
    seen = []
    for tab in (iq, afmf, shooting_tab(camera)):
        seen.extend(walk_registered_pages(camera, (tab,), tab))
    roots = [(setup,), (setup, camera.symbols['setup_base_table']),
             (setup, camera.symbols['setup_button_table']),
             (setup, camera.symbols['setup_show_table']),
             (setup, camera.symbols['setup_save_table'])]
    for root in roots:
        seen.extend(walk_registered_pages(camera, root, iq))
        if word(camera, 'menu_node') not in (iq, setup):
            navigate(camera, 'LEFT')
            assert word(camera, 'menu_node') == setup
    print(f'{camera.preset}: tested registered full pages {sorted({name for name, _ in seen})}', flush=True)
    for identity, path in seen:
        if path[0] != setup:
            continue
        enter_playback_setup(camera)
        for selector in path[1:]:
            descend(camera, selector)
        check_exit(camera, f'PLAY > {identity}')


@pytest.mark.slow
@pytest.mark.parametrize('menu_camera', RELEASE_PRESETS, indirect=True)
def test_dynamic_page_shutter_exit(menu_camera):
    camera = menu_camera
    open_release_iq(camera)
    check_dynamic_pages(camera)


@pytest.mark.slow
@pytest.mark.parametrize('menu_camera', RELEASE_PRESETS, indirect=True)
def test_disposable_shutter_exit(menu_camera):
    camera = menu_camera
    open_release_iq(camera)
    check_disposable_pages(camera)
