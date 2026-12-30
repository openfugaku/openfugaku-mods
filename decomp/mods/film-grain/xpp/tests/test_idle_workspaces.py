"""Enabled still effects retain no native C heap workspace between captures.

Both documents are present before boot. Runtime HALATION changes and the native
Q/Fn assignment pages use physical input; guest settings/heap state is read only.
"""
import copy
import json
import struct

import pytest

from decomp.mods.lib.settings.runtime_layout import COUNT_OFFSET, MAX_FILES
from decomp.tools import mod_ninja
from decomp.mods.film_grain.xpp.tests.effects_board import available_reason, boot_camera, mod_word
from emulator.viewer.xpp.mod_menu import TABLE_BYTES, ModMenu
from decomp.mods.film_grain.xpp.tests.test_combined_still import REQUEST, SETTINGS, SPECS
from decomp.mods.lib.menu.xpp.tests.xt20_menu import BUTTON_LIST, FN_LIST, NODE, menu_state
from decomp.mods.lib.menu.xpp.tests.test_nested_pages import close_menu, open_setup
from decomp.mods.lib.menu.xpp.tests.xt20_menu import QUICK_GRID
from tools.sd_boot import xpp_mods
from tools.walkthroughs.inventory import Inventory


OWNERS = ('color-chrome', 'halation', 'mist')
POINTERS = ('color_chrome_tables', 'halation_tables', 'mist_memory')
READY = ('color_chrome_ready', 'halation_ready', 'mist_ready')
BUILDING = ('color_chrome_building', 'halation_building', 'mist_building')
FAILED = ('color_chrome_table_failed', 'halation_table_failed', 'mist_memory_failed')

# Stock X-T20 2.11 sbrk (0xce7964): ARM 0xce7974 reads this break word;
# 0xce7978..0xce7988 compare break + request + 0x20 <= 0x1383d88.
# This is uncommitted growth, not free-list bytes or an empty-heap assumption.
C_BREAK = 0xF83410
C_BREAK_LIMIT = 0x1383D68


def _owner_state(camera):
    """ARM32 layout from lib/settings/include/x70_settings.h (runtime_layout)."""
    runtime = camera.symbols['x70_settings_runtime']
    count = camera.word(runtime + COUNT_OFFSET)
    assert 0 <= count <= MAX_FILES, count
    result = {}
    for index in range(count):
        owner = camera.word(runtime + 4 * index)
        assert owner, index
        name = bytes(camera.board.read_physical(camera.word(owner), 128))
        assert b'\0' in name, (index, name)
        name = name.split(b'\0', 1)[0].decode('ascii')
        assert name not in result, name
        state, status, handle, size, save, loads, saves, errors, last_error = struct.unpack(
            '<9i', bytes(camera.board.read_physical(owner + 32, 36)))
        result[name] = dict(state=state, loads=loads, registered=camera.word(owner + 104),
                            last_error=last_error)
    return result


def _wait_loaded(camera):
    """Wait for successful owner loads and settled posted UI work, within a budget."""
    previous = None
    for _ in range(120):
        owners = _owner_state(camera)
        errors = {name: row for name, row in owners.items() if row['last_error']}
        assert not errors, errors
        loaded = set(OWNERS) <= owners.keys() and all(
            row['state'] == 2 and row['loads'] > 0 and row['registered'] == 2
            for row in owners.values())
        posts = tuple(camera.word(camera.symbols['xpp_menu_post_counts'] + i * 4) for i in range(3))
        building = tuple(mod_word(camera, name) for name in BUILDING)
        snapshot = (owners, posts, building)
        if loaded and not any(building) and snapshot == previous:
            return owners
        previous = snapshot
        camera.run(10_000_000)
    raise AssertionError(('settings/UI callbacks did not settle', previous))


def _idle(camera, label):
    values = {name: mod_word(camera, name) for name in (*POINTERS, *READY, *FAILED, *BUILDING)}
    assert all(value == 0 for value in values.values()), (label, values)
    brk = camera.word(C_BREAK)
    assert 0x1203D88 <= brk <= C_BREAK_LIMIT, (label, hex(brk))
    growth = C_BREAK_LIMIT - brk
    assert growth >= 128 * 1024, (label, growth, values)
    return dict(label=label, brk=brk, growth=growth, effects=values)


def _press(camera, key):
    before = menu_state(camera)
    camera.press(key, hold=15_000_000, after=300_000_000,
                 until=lambda: menu_state(camera) != before)
    assert menu_state(camera) != before, (key, before, {hex(at): camera.word(at) for at in (0x1bb053c, 0x1bb05c8, 0x114c40a, 0x11df5fc, 0x1158d54, 0x11cfa30, 0x11cff58, 0x11d2d38, 0x114b3c0)})


def _row(camera, table, index):
    assert camera.word(NODE) == table, (hex(table), menu_state(camera))
    count = camera.word(NODE + 0x10)
    assert 0 <= index < count <= 256, (index, count)
    for _ in range(2 * count + 1):
        cursor = camera.word(NODE + 8)
        if cursor == index:
            return
        _press(camera, 'UP' if cursor > index else 'DOWN')
        assert camera.word(NODE) == table, menu_state(camera)
    raise AssertionError(('cursor failed to reach row', table, index))


def _rows(camera, table):
    pointer = camera.word(table + 16)
    assert pointer and pointer % 4 == 0, (hex(table), hex(pointer))
    end = camera.facts['menu_tree']['value']['descriptor']['end_key']
    rows = []
    for index in range(256):
        key, child = struct.unpack('<2I', bytes(camera.board.read_physical(pointer + 8 * index, 8)))
        if key == end and child == 0:
            return rows
        rows.append((key, child))
    raise AssertionError(('unterminated menu rows', hex(table)))


def _select_halation(camera, menu, value):
    """Find the live HALATION row through nested mod pages, then commit natively."""
    close_menu(camera)
    _press(camera, 'EXE_M')
    table = camera.symbols['recmenu_image_table']
    # Open I.Q. using the native tab bar; this also warms ordinary menu caches.
    tabs = camera.facts['menu_tree']['value']['nodes']['0']['address']
    for _ in range(8):
        if camera.word(NODE) == tabs:
            break
        _press(camera, 'LEFT')
    assert camera.word(NODE) == tabs
    matches = [i for i, (_, child) in enumerate(_rows(camera, tabs)) if child == table]
    assert len(matches) == 1, matches
    _row(camera, tabs, matches[0])
    _press(camera, 'RIGHT')
    assert camera.word(NODE) == table
    item = camera.symbols['halation_strength_item']
    wanted, popup = menu.row_key(item), menu.table(item)
    assert wanted is not None and popup is not None
    allowed = menu.page_tables_shown() | {table}
    pending, seen, route = [(table, ())], set(), None
    while pending and len(seen) < 128:
        current, path = pending.pop(0)
        if current in seen:
            continue
        seen.add(current)
        for index, (key, child) in enumerate(_rows(camera, current)):
            if key == wanted:
                route = (*path, (current, index, popup))
                break
            if child in allowed and len(path) < 8:
                pending.append((child, (*path, (current, index, child))))
        if route is not None:
            break
    assert route is not None, ('HALATION row absent from live nested pages', wanted, sorted(seen))
    for parent, index, child in route:
        _row(camera, parent, index)
        _press(camera, 'RIGHT')
        assert camera.word(NODE) == child, (parent, index, child, menu_state(camera))
    _row(camera, popup, value)
    _press(camera, 'EXE_M')
    assert camera.word(NODE) != popup
    assert mod_word(camera, 'halation_strength') == value
    close_menu(camera)


def _assignment_pages(camera):
    close_menu(camera)
    open_setup(camera)
    setup = camera.word(NODE)
    buttons = [i for i, (_, child) in enumerate(_rows(camera, setup)) if child == BUTTON_LIST]
    assert len(buttons) == 1, buttons
    _row(camera, setup, buttons[0])
    _press(camera, 'RIGHT')
    for child in (QUICK_GRID, FN_LIST):
        matches = [i for i, (_, target) in enumerate(_rows(camera, BUTTON_LIST)) if target == child]
        assert len(matches) == 1, (child, matches)
        _row(camera, BUTTON_LIST, matches[0])
        _press(camera, 'EXE_M')
        assert camera.word(NODE) == child
        camera.run(100_000_000)
        before = camera.word(NODE + 8)
        _press(camera, 'DOWN')
        assert camera.word(NODE) == child and camera.word(NODE + 8) != before
        _press(camera, 'DISP_B')
        assert camera.word(NODE) == BUTTON_LIST
    close_menu(camera)


@pytest.mark.skipif(available_reason() is not None, reason='needs X-T20 inputs and toolchain')
@pytest.mark.ninja_build(REQUEST)
@pytest.mark.timeout(1800, method='thread')
@pytest.mark.slow
def test_graph_idle_workspaces_and_runtime_grain(tmp_path_factory):
    assert len(SPECS) == 35
    build = mod_ninja.build(REQUEST)
    manifest = json.loads((build / 'manifest.json').read_text())
    assert all(row['available'] for row in manifest['availability']), manifest['availability']
    root = tmp_path_factory.mktemp('idle-workspace-image')
    xpp_mods.compose_card('xt20-211', build, root / 'sd-card')
    image = (root / 'sd-card/ffboot.bin').read_bytes()
    on = copy.deepcopy(SETTINGS)
    on.update({'color-chrome': {'effect': 'strong', 'blue': 'strong'},
               'halation': {'strength': 'strong'}, 'mist': {'grade': '1/8', 'type': 'black'}})
    on['screen'].update(framing_guideline='golden_ratio')
    on['controls'] = {'dial': {'version': 3, 'drive_dial': {
        'action': 'drive', 'positions': ['movie', 'BKT1', 'BKT2', 'BKT1', 'cl', 's',
                                         'adv1', 'adv2', 'multiple_exposure', 'panorama']}}}
    off = copy.deepcopy(on)
    off.update({'color-chrome': {'effect': 'off', 'blue': 'off'},
                'halation': {'strength': 'off'}, 'mist': {'grade': 'off', 'type': 'black'}})
    snapshots = []
    for label, settings in (('on', on), ('off', off)):
        camera = boot_camera(tmp_path_factory, 'idle-workspaces-' + label, ffboot=image,
            card_files={'FUJIMOD/SETTINGS.JSN': json.dumps(settings).encode()})
        camera.symbols.update({name: int(value, 16) for name, value in manifest['symbols'].items()})
        camera.root.joinpath('built').symlink_to(build)
        try:
            _wait_loaded(camera)
            camera.run(1_000_000_000)
            expected = 2 if label == 'on' else 0
            for name in ('color_chrome_effect', 'color_chrome_blue'):
                assert mod_word(camera, name) == expected, (label, name)
            assert mod_word(camera, 'halation_strength') == (3 if label == 'on' else 0)
            assert mod_word(camera, 'mist_grade') == (1 if label == 'on' else 0)
            snapshots.append(_idle(camera, 'boot-' + label))
            print(json.dumps(snapshots[-1]), flush=True)
            if label == 'on':
                menu = ModMenu(Inventory(build), camera.board.read_memory, table_bytes=TABLE_BYTES)
                _select_halation(camera, menu, 3)
                _assignment_pages(camera)
                warm = _idle(camera, 'runtime-warm-on')
                for value in (0, 3):
                    _select_halation(camera, menu, value)
                    _assignment_pages(camera)
                    sample = _idle(camera, 'runtime-halation-' + str(value))
                    assert abs(sample['brk'] - warm['brk']) <= 8192, (warm, sample)
                    assert mod_word(camera, 'color_chrome_effect') == 2
                    assert mod_word(camera, 'color_chrome_blue') == 2
                    assert mod_word(camera, 'clarity_value') != 0
                    assert mod_word(camera, 'shape_guide') == 4
                    snapshots.append(sample)
        finally:
            camera.board.close()
    boot_on, boot_off = snapshots[0], snapshots[-1]
    assert boot_on['label'] == 'boot-on' and boot_off['label'] == 'boot-off'
    assert abs(boot_on['brk'] - boot_off['brk']) <= 8192, (boot_on, boot_off)
    (root / 'idle-workspaces.json').write_text(json.dumps(snapshots, indent=2) + '\n')
