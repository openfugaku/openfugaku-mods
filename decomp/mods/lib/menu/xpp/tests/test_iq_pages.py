"""Native REC I.Q. page trees on small and release X-T20 selections."""
import json
import time
from pathlib import Path

import pytest

from tools import firmware_registry as registry
from tools.sd_boot import xpp_availability
from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, cursor, menu_state
from decomp.mods.lib.menu.xpp.tests.test_nested_pages import press_once as nested_press_once, select_row, close_menu, open_setup
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR
from tools import stock_facts

RELEASE = tuple('fujimod aspect-ratio surround-view desqueeze jpeg-max noise-reduction framing-guideline film-sims card-films color-chrome halation light-leaks film-borders clarity tone-curve tone-steps d-range-priority highlight-meter raw-view f-log controls menu-theme focalized-ui recipes snap-focus recipe-exif hide-films disposable date-stamp hud-layout menu-order usb-debug sd-volume-name date-folders raw-exposure'.split())


# The large selection is the supported subset on the nested-menu branch.
# Keep the full release case executable for the integration branch.
BLOCKED = frozenset('color-chrome halation light-leaks film-borders clarity focalized-ui disposable date-stamp raw-exposure'.split())
LARGE = tuple(name for name in RELEASE if name not in BLOCKED)
EFFECTS = ('halation', 'light-leaks', 'film-borders', 'date-stamp', 'menu-order')


def press_once(camera, key):
    if key != 'DISP_B':
        return nested_press_once(camera, key)
    before = menu_state(camera)
    flags = camera.symbols['xpp_menu_key_flags'] + 9 * 4
    backs = camera.symbols['xpp_menu_page_backs']
    observed = (camera.word(flags), camera.word(backs))
    # A large selection can still be drawing when BACK is pressed. Hold the
    # physical input longer; the caller still asserts exactly one native pop.
    camera.press(key, hold=30_000_000, until=lambda: menu_state(camera) != before)
    after = menu_state(camera)
    if after == before:
        camera.save(camera.root / 'back-failure.png')
    assert after != before, (key, before, after, observed,
                             (camera.word(flags), camera.word(backs)))


def wrap_once(camera, key):
    wraps = camera.symbols['xpp_menu_edge_wraps']
    before = camera.word(wraps)

    def handled():
        return camera.word(wraps) > before

    # A one-row page wraps onto itself, so its cursor cannot witness the event.
    camera.press(key, hold=30_000_000, held_until=handled, until=handled)
    camera.run(150_000_000)
    assert camera.word(wraps) == before + 1


def label_text(camera, resource):
    if resource >> 24 != 0xfe:
        return ''
    index = resource & 0xffffff
    assert index < camera.label_count
    pointer = camera.symbols['xpp_menu_labels'] + index * 32
    return bytes(camera.board.read_physical(pointer, 32)).split(b'\0')[0].decode()


def label_rows(camera, table):
    resources = camera.word(table + 0x14)
    def caption(resource):
        if resource < 0x10000:
            return ''
        tagged = label_text(camera, resource)
        if tagged:
            return tagged
        if resource < 0x4000000 and camera.word(resource) == 0x54787058:  # XPP_MENU_TEXT
            return bytes(camera.board.read_physical(camera.word(resource + 4), 64)).split(b'\0')[0].decode()
        return ''
    return [(caption(camera.word(resources + row * 48 + 4))
             or caption(camera.word(resources + row * 48 + 8)))
            for row in range(len(rows(camera, table)))]


@pytest.fixture(params=['small', 'large', 'fixture', 'release'])
def iq_camera(request, tmp_path):
    reason = available()
    if reason:
        pytest.skip(reason)
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    preset, card_files = request.param if isinstance(request.param, tuple) else (request.param, None)
    selection = {
        'small': ('aspect-ratio', 'menu-order'),
        'large': LARGE,
        'fixture': (str(Path(__file__).with_name('iq_pages_test')),),
        'release': RELEASE,
        'native-release': tuple(name for name in RELEASE if name != 'focalized-ui'),
        'devtools': ('fujimod', 'menu-order', 'snap-focus', 'usb-debug', 'recipes'),
        'effects': EFFECTS,
    }[preset]
    # Exercise the same dedicated target ports as the development SD card builder.
    directories = tuple(Path(name) if '/' in name else xpp_availability.build_directory(name, 'xt20-211')
                        for name in selection)
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request(directories, target='xt20-211', region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    assert all(row['available'] for row in manifest['availability']), manifest['availability']
    xpp_mods.compose_card('xt20-211', build, tmp_path / 'sd-card')
    board, options, result = verify.ready_board(
        'xt20-211', (tmp_path / 'sd-card/ffboot.bin').read_bytes(), 600_000_000,
        card_files=card_files, settle_instructions=400_000_000)
    try:
        assert result['failure'] is None and result['rec_reached_at'] is not None, result
        facts = json.loads(stock_facts.firmware_file(registry.load('xt20-211'), 'facts.json').read_text())['facts']
        camera = Camera(board, facts, options['xpp_adc']['samples'])
        target = json.loads((registry.ROOT / 'decomp/mods/targets/xt20-211.json').read_text())
        camera.symbols = {name: int(value, 16) for name, value in {**target['symbols'], **manifest['symbols']}.items()}
        camera.root = registry.ROOT / 'out/iq-pages-graphs' / f'{preset}-{time.time_ns()}'
        camera.root.mkdir(parents=True)
        camera.selection = preset
        capacity = target['menu_layout']['capacity']
        camera.page_capacity = capacity['pages']
        camera.label_count = capacity['entries'] + capacity['value_pool'] + 2 * camera.page_capacity
        print(f'I.Q. screenshots: {camera.root}', flush=True)
        camera.frame = board.latest_frames.get(0)
        status = camera.word(camera.symbols['xpp_menu_status'])
        used = camera.word(camera.symbols['xpp_menu_values_used'])
        print(f'Engine status={status}, pooled values={used}, selected mods={len(selection)}', flush=True)
        assert status == 0, (status, used, selection)
        catalog = camera.word(0x2924fb8)
        captions = {}
        for resource in range(1, 0xbe7):
            lines = camera.word(catalog + 8 * resource + 4)
            if not 0 < lines < 0x4000000:
                continue
            text = camera.word(lines)
            if not 0 < text < 0x4000000:
                continue
            raw = bytes(camera.board.read_physical(text, 128))
            caption = raw.decode('utf-16-le', errors='replace').split('\0')[0]
            if caption in ('BACK', 'EXIT'):
                captions[hex(resource)] = caption
        assert captions.get('0x467') == 'BACK' and captions.get('0x94e') == 'EXIT', captions
        print(f'Native footer captions: {captions}', flush=True)
        (camera.root / 'footer-captions.json').write_text(json.dumps(captions))
        if preset == 'large':
            disable_build_overlay(camera)
        yield camera
    finally:
        board.close()


def disable_build_overlay(camera):
    """Use native controls so the existing debug watermark does not cover the footer."""
    def labeled_row(table, label):
        resources = camera.word(table + 0x14)
        for row in range(len(rows(camera, table))):
            for word in (1, 2):
                resource = camera.word(resources + row * 48 + word * 4)
                caption = label_text(camera, resource)
                if caption == label:
                    return row
        raise AssertionError(label)
    assert camera.word(camera.symbols['build_overlay_enabled']) == 0
    open_setup(camera)
    setup = camera.word(NODE)
    select_row(camera, setup, labeled_row(setup, 'FUJIMOD SET-UP'))
    press_once(camera, 'RIGHT')
    fujimod = camera.word(NODE)
    select_row(camera, fujimod, labeled_row(fujimod, 'DEV TOOLS'))
    press_once(camera, 'RIGHT')
    settings = camera.word(NODE)
    select_row(camera, settings, labeled_row(settings, 'DEVELOPER SETTING'))
    press_once(camera, 'RIGHT')
    tools = camera.word(NODE)
    camera.run(300_000_000)
    camera.save(camera.root / 'devtools-top.png')
    for edge, key, wanted in ((0, 'UP', len(rows(camera, tools)) - 1),
                              (len(rows(camera, tools)) - 1, 'DOWN', 0)):
        select_row(camera, tools, edge)
        wrap_once(camera, key)
        assert camera.word(NODE) == tools and cursor(camera) == wanted, (
            key, cursor(camera), wanted, camera.word(camera.symbols['ui_mode']) & 0xff,
            bytes(camera.board.read_physical(NODE + 32, len(rows(camera, tools)))))
    press_once(camera, 'DISP_B')
    assert camera.word(NODE) == settings and camera.word(NODE + 0x850) & 0xff == 1
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == tools
    select_row(camera, tools, labeled_row(tools, 'BUILD OVERLAY'))
    press_once(camera, 'RIGHT')
    popup = camera.word(NODE)
    for value in (1, 0):
        select_row(camera, popup, value)
        assert camera.word(camera.symbols['build_overlay_enabled']) == value
        press_once(camera, 'EXE_M')
        assert camera.word(NODE) == tools
        if value:
            press_once(camera, 'RIGHT')
            assert camera.word(NODE) == popup
    assert camera.word(camera.symbols['build_overlay_enabled']) == 0
    close_menu(camera)
    # Restore the I.Q. tab as the native remembered menu entry point.
    press_once(camera, 'EXE_M')
    press_once(camera, 'LEFT')
    select_row(camera, TAB_BAR, 0)
    press_once(camera, 'RIGHT')
    # Let the native redraw finish before a release-triggered BACK press.
    camera.run(300_000_000)
    assert camera.word(NODE) == camera.symbols['recmenu_image_table']
    camera.save(camera.root / 'iq-after-overlay-off.png')
    close_menu(camera)


def rows(camera, table):
    pointer = camera.word(table + 0x10)
    result = []
    for index in range(256):
        key, child = camera.word(pointer + 8 * index), camera.word(pointer + 8 * index + 4)
        if key == 0x7ffffffe:
            assert child == 0
            return result
        result.append((key, child))
    raise AssertionError('unterminated native list')


def test_native_iq_tree_navigation(iq_camera):
    camera = iq_camera
    iq = camera.symbols['recmenu_image_table']
    pages = camera.symbols['xpp_menu_pages']
    page_end = pages + 28 * camera.page_capacity
    seen, popup_count = set(), 0
    placeholders = camera.word(camera.symbols['xpp_menu_layout_placeholders'])
    captions = camera.symbols['FM_Menu_pageCaptions']
    sublist_index = camera.word(camera.symbols['setup_save_table']) & 0xffff

    def screenshot(name):
        camera.run(300_000_000)
        camera.save(camera.root / (name + '.png'))

    def is_page(table):
        return any(base <= table < base + page_end - pages and (table - base) % 28 == 0
                   for base in (pages, captions))

    def walk(table):
        nonlocal popup_count
        assert camera.word(NODE) == table
        assert camera.word(table) == (camera.word(iq) & 0xffff0000) | sublist_index
        seen.add(table)
        contents = rows(camera, table)
        if camera.selection == 'fixture' and table == camera.symbols['xpp_menu_pages']:
            assert len(contents) == 2  # alias plus one stable disabled placeholder
        selectable = [i for i in range(len(contents)) if camera.board.read_physical(NODE + 32 + i, 1)[0] not in (2, 3)]
        assert selectable
        screenshot(f'page-{(table-pages)//28:02d}')
        for edge, key, destination in ((selectable[0], 'UP', selectable[-1]), (selectable[-1], 'DOWN', selectable[0])):
            select_row(camera, table, edge)
            wrap_once(camera, key)
            assert camera.word(NODE) == table and cursor(camera) == destination, (key, hex(table), cursor(camera), destination)
        popup_checked = False
        for row, (_, child) in enumerate(contents):
            if is_page(child):
                select_row(camera, table, row)
                depth = camera.word(camera.symbols['menu_rec_depth'])
                press_once(camera, 'RIGHT')
                active = camera.word(NODE)
                assert active == child or (child >= captions and active == pages + child - captions)
                assert camera.word(camera.symbols['menu_rec_depth']) == depth + 1
                walk(active)
                press_once(camera, 'LEFT')
                assert camera.word(NODE) == table and cursor(camera) == row
                assert camera.word(camera.symbols['menu_rec_depth']) == depth
                press_once(camera, 'EXE_M')
                assert camera.word(NODE) == active
                press_once(camera, 'DISP_B')
                assert camera.word(NODE) == table and cursor(camera) == row
                assert camera.word(NODE + 0x850) & 0xff == 1
            elif not popup_checked and row in selectable and child and camera.word(child + 0x10) and (camera.word(child) >> 16) != 6:
                # A real value popup, through native RIGHT then BACK. Action-only
                # and placeholder children have no rows and cannot qualify this.
                select_row(camera, table, row)
                press_once(camera, 'RIGHT')
                assert camera.word(NODE) == child
                screenshot(f'popup-{(table-pages)//28:02d}-{row}')
                press_once(camera, 'DISP_B')
                assert camera.word(NODE) == table and cursor(camera) == row
                press_once(camera, 'RIGHT')
                assert camera.word(NODE) == child
                press_once(camera, 'EXE_M')
                assert camera.word(NODE) == table and cursor(camera) == row
                popup_count += 1
                popup_checked = True

    press_once(camera, 'EXE_M')
    assert camera.word(NODE) == iq
    stock_pointer = camera.symbols['recmenu_image_rows']
    stock_keys = [camera.word(stock_pointer + 8 * i) for i in range(18)]
    retained_keys = [key for key, _ in rows(camera, iq) if key in stock_keys]
    assert retained_keys and retained_keys[0] == stock_keys[0]
    assert retained_keys == [key for key in stock_keys if key in retained_keys]
    if camera.selection == 'small':
        assert retained_keys == stock_keys
    if camera.selection != 'fixture':
        for name in ('setup_func_set_table', 'quick_menu_item_table'):
            table = camera.symbols[name]
            resources = camera.word(table + 0x14)
            count = sum(any(label_text(camera, camera.word(resources + row * 48 + word * 4)) == 'OUTSIDE FRAME DISPLAY'
                            for word in (1, 2)) for row in range(len(rows(camera, table))))
            assert count == 1, (name, count)
    screenshot('iq-list')
    if 'recipes_lite_count' in camera.symbols:
        assert camera.word(camera.symbols['recipes_lite_count']) == 0
        recipe_row = label_rows(camera, iq).index('LOAD RECIPE')
        select_row(camera, iq, recipe_row)
        press_once(camera, 'RIGHT')
        popup = camera.word(NODE)
        assert len(rows(camera, popup)) == 1
        resource = camera.word(camera.word(popup + 20) + 4)
        assert camera.word(resource) == 0x54787058  # XPP_MENU_TEXT
        text = bytes(camera.board.read_physical(camera.word(resource + 4), 64)).split(b'\0')[0]
        assert text == b'NO RECIPES ON CARD'
        screenshot('recipes-empty')
        press_once(camera, 'EXE_M')
        assert camera.word(NODE) == iq
        assert camera.word(camera.symbols['recipes_lite_applied']) == 0
    for row, (_, child) in enumerate(rows(camera, iq)):
        if is_page(child):
            select_row(camera, iq, row)
            if not seen:
                screenshot('iq-mod-pages')
            press_once(camera, 'RIGHT')
            active = camera.word(NODE)
            assert active == child or (child >= captions and active == pages + child - captions)
            walk(active)
            press_once(camera, 'DISP_B')
            assert camera.word(NODE) == iq and cursor(camera) == row
    if camera.selection != 'small':
        assert seen and popup_count > 0
    assert camera.word(camera.symbols['xpp_menu_layout_placeholders']) == placeholders
    if camera.selection == 'fixture':
        assert placeholders == 1
        assert len(seen) == 3
        assert len(rows(camera, iq)) == 20  # keep contextual alias, omit empty alias
    assert camera.word(camera.symbols['xpp_menu_page_backs']) >= len(seen)
    assert camera.word(camera.symbols['xpp_menu_status']) == 0
    # Native I.Q. edge still changes tab, while BACK at this level exits.
    select_row(camera, iq, 0)
    press_once(camera, 'UP')
    assert camera.word(NODE) != iq
    close_menu(camera)
    assert not camera.word(NODE + 0x850) & 0xff
    (camera.root / 'coverage.json').write_text(json.dumps(dict(
        selection=camera.selection, pages=[hex(p) for p in sorted(seen)], popups=popup_count), indent=2))


def test_stock_iq_reference(tmp_path):
    """Unmodified stock list and EXIT footer for native screenshot comparison."""
    reason = available()
    if reason:
        pytest.skip(reason)
    from tools.sd_boot.xpp_audit_run import stock_card
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    subject = stock_card('xt20-211')
    board, options, result = verify.ready_board('xt20-211', subject.ffboot, 600_000_000,
                                                settle_instructions=400_000_000)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    facts = json.loads(stock_facts.firmware_file(registry.load('xt20-211'), 'facts.json').read_text())['facts']
    camera = Camera(board, facts, options['xpp_adc']['samples'])
    root = registry.ROOT / 'out/iq-pages-graphs' / f'stock-{time.time_ns()}'
    root.mkdir(parents=True)
    try:
        camera.frame = board.latest_frames.get(0)
        press_once(camera, 'EXE_M')
        assert camera.word(NODE) == 0xea38e4
        assert len(rows(camera, 0xea38e4)) == 18
        camera.run(300_000_000)
        camera.save(root / 'iq-list.png')
        print(f'Stock I.Q. screenshot: {root}', flush=True)
    finally:
        board.close()
