"""Three declared native SET-UP pages: descent, value commit and cursor restoration."""
import json
import time
from pathlib import Path

import pytest

from tools import firmware_registry as registry
from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, SETUP_TAB, SETUP_LIST, cursor, menu_state
from decomp.mods.lib.menu.xpp.tests.test_setup_list import TAB_BAR
from tools import stock_facts

MOD = Path(__file__).with_name('nested_test')


def press_once(camera, key):
    before = menu_state(camera)
    def changed():
        return menu_state(camera) != before
    if key in ('UP', 'DOWN'):
        # Native tab redraw can delay the first event beyond 15M instructions
        # (16M observed). Release on that event, before any held-key repeat.
        camera.press(key, hold=30_000_000, held_until=changed, until=changed)
    else:
        # MENU acts on release; BACK needs the existing XPP debounce interval.
        camera.press(key, hold=11_000_000 if key == 'DISP_B' else 15_000_000, until=changed)
    assert changed(), key


def select_row(camera, table, row):
    for _ in range(40):
        assert camera.word(NODE) == table
        if cursor(camera) == row:
            return
        press_once(camera, 'UP' if cursor(camera) > row else 'DOWN')
    assert cursor(camera) == row


def open_setup(camera):
    press_once(camera, 'EXE_M')
    press_once(camera, 'LEFT')
    select_row(camera, TAB_BAR, SETUP_TAB)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == SETUP_LIST


def close_menu(camera):
    for _ in range(8):
        if not camera.word(NODE + 0x850) & 0xff:
            return
        press_once(camera, 'DISP_B')
    assert not camera.word(NODE + 0x850) & 0xff


@pytest.fixture(scope='module')
def nested_camera(tmp_path_factory):
    reason = available()
    if reason:
        pytest.skip(reason)
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    root = tmp_path_factory.mktemp('nested-menu')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request((MOD,), target='xt20-211', region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    xpp_mods.compose_card('xt20-211', build, root / 'sd-card')
    board, options, result = verify.ready_board(
        'xt20-211', (root / 'sd-card/ffboot.bin').read_bytes(), 600_000_000,
        settle_instructions=400_000_000)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    facts = json.loads(stock_facts.firmware_file(registry.load('xt20-211'), 'facts.json').read_text())['facts']
    camera = Camera(board, facts, options['xpp_adc']['samples'])
    camera.root = registry.ROOT / "out/menu-nested-graphs" / str(time.time_ns())
    camera.root.mkdir(parents=True)
    print(f"Native menu screenshots: {camera.root}", flush=True)
    camera.symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    camera.frame = board.latest_frames.get(0)
    try:
        yield camera
    finally:
        board.close()


def test_three_native_pages_restore_parent_cursor_and_reopen(nested_camera):
    camera = nested_camera
    pages = camera.symbols['xpp_menu_pages']
    tables = [pages + 28 * i for i in range(4)]

    def screenshot(name):
        camera.run(300_000_000)
        camera.save(camera.root / (name + '.png'))

    def check_caption(table, row, page):
        camera.run(300_000_000)
        caption = camera.word(camera.word(table + 16) + row * 8 + 4)
        assert caption != page
        resources = camera.word(caption + 20)
        enabled = bool(camera.word(camera.symbols['nested_test_value']))
        expected = camera.symbols['nested_test_caption_on' if enabled else 'nested_test_caption_off']
        target = json.loads((registry.ROOT / 'decomp/mods/targets/xt20-211.json').read_text())
        bias = int(target['menu_layout']['text_words']['declared_bias'], 0)
        assert camera.word(resources + 8) == expected + bias

    def check_context(table, context, opener, selected=1):
        for _ in range(40):
            if cursor(camera) == 0:
                break
            phases = camera.symbols['nested_test_up_phases']
            phases_before = [camera.word(phases + 4 * i) for i in range(3)]
            before = (camera.word(NODE), cursor(camera), camera.word(NODE + 0xc),
                      bytes(camera.board.read_physical(NODE + 0x20, 2)).hex())
            press_once(camera, 'UP')
            after = (camera.word(NODE), cursor(camera), camera.word(NODE + 0xc),
                     bytes(camera.board.read_physical(NODE + 0x20, 2)).hex())
            delta = [camera.word(phases + 4 * i) - phases_before[i] for i in range(3)]
            print(f'Context {context} action selection: {before} -> {after}; UP phases {delta}', flush=True)
            if camera.word(camera.symbols['nested_test_filter_status']) == 0:
                assert delta == [1, 0, 1], delta
            assert camera.word(NODE) == table, (context, before, after)
        assert camera.word(NODE) == table and cursor(camera) == 0
        probes = camera.symbols['nested_test_probes']
        before = camera.word(probes)
        camera.press('EXE_M', hold=9_000_000, until=lambda: camera.word(probes) > before)
        assert camera.word(probes) == before + 1
        assert camera.word(camera.symbols['nested_test_filter_status']) == 0
        assert camera.word(NODE) == table
        assert camera.word(camera.symbols['nested_test_seen_context']) == context
        assert camera.word(camera.symbols['nested_test_seen_opener']) == camera.symbols[opener]
        select_row(camera, table, selected)

    try:
        open_setup(camera)
        # Stock USER SETTING sub-list for visual comparison with the mod pages.
        select_row(camera, SETUP_LIST, 0)
        press_once(camera, 'RIGHT')
        screenshot('stock-sub-list')
        press_once(camera, 'DISP_B')
        select_row(camera, SETUP_LIST, 4)
        press_once(camera, 'RIGHT')
        screenshot('stock-short-sub-list')
        press_once(camera, 'DISP_B')
        select_row(camera, SETUP_LIST, 7)
        check_caption(SETUP_LIST, 7, tables[0])
        press_once(camera, 'RIGHT')
        assert camera.word(NODE) == tables[0]
        screenshot('root')
        select_row(camera, tables[0], 1)
        press_once(camera, 'EXE_M')
        assert camera.word(NODE) == tables[1]
        screenshot('child')
        select_row(camera, tables[1], 1)
        press_once(camera, 'RIGHT')
        assert camera.word(NODE) == tables[2]
        screenshot('grandchild')
        for value, key in ((1, 'DOWN'), (0, 'UP'), (1, 'DOWN')):
            press_once(camera, 'RIGHT')
            press_once(camera, key)
            press_once(camera, 'EXE_M')
            assert camera.word(camera.symbols['nested_test_value']) == value
            assert camera.word(NODE) == tables[2]
        screenshot('grandchild-on')
        press_once(camera, 'DISP_B')
        assert camera.word(NODE) == tables[1] and cursor(camera) == 1
        screenshot('back-child')
        check_context(tables[1], 18, 'nested_child')
        press_once(camera, 'DISP_B')
        assert camera.word(NODE) == tables[0] and cursor(camera) == 1
        screenshot('back-root')
        check_context(tables[0], 17, 'nested_root')
        press_once(camera, 'RIGHT')
        assert camera.word(NODE) == tables[1]
        press_once(camera, 'LEFT')
        assert camera.word(NODE) == tables[0] and cursor(camera) == 1
        select_row(camera, tables[0], 2)
        check_caption(tables[0], 2, tables[3])
        press_once(camera, 'RIGHT')
        assert camera.word(NODE) == tables[3]
        screenshot('alias')
        check_context(tables[3], 23, 'nested_alias', selected=0)
        press_once(camera, 'DISP_B')
        assert camera.word(NODE) == tables[0] and cursor(camera) == 2
        screenshot('back-alias')
        check_context(tables[0], 17, 'nested_root')
        press_once(camera, 'DISP_B')
        assert camera.word(NODE) == SETUP_LIST and cursor(camera) == 7
        close_menu(camera)
        assert not camera.word(NODE + 0x850) & 0xff
        open_setup(camera)
        select_row(camera, SETUP_LIST, 7)
        check_caption(SETUP_LIST, 7, tables[0])
        press_once(camera, 'RIGHT')
        assert camera.word(NODE) == tables[0]
        screenshot('reopen')
        check_context(tables[0], 17, 'nested_root')
        assert camera.word(camera.symbols['nested_test_value']) == 1
        assert camera.word(camera.symbols['xpp_menu_status']) == 0
    finally:
        close_menu(camera)
