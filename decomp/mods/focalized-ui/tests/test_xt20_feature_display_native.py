"""Drive the X-T20 FEATURE DISPLAY toggle and reboot with the saved file."""
import json
import struct

import pytest

from decomp.mods.focalized_ui.tests.xt20_image_request import image_request
from decomp.tools import mod_ninja_xpp
from emulator.viewer.xpp.walkthrough import MENU_CONTROLS, XppCamera
from tools.emulator.prepare.card import CardBusy, InvalidFile
from tools.sd_boot.xpp_mods import load_target
from tools.walkthroughs.inventory import Inventory

BUILD = image_request('fujimod', 'focalized-ui')
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
FOCAL = 110
WAIT = 420_000_000
TAB_LIST, SETUP, USER_SETTING = 0xec03a4, 0xeb1858, 0xeac3ac
ROW_END = 0x7ffffffe
pytestmark = [
    pytest.mark.ninja_build(BUILD),
    pytest.mark.slow,
    pytest.mark.focalized_ui_cpu_seconds(1500),
    pytest.mark.timeout(1800),
]


def test_xt20_feature_display_applies_and_persists(tmp_path):
    inventory = Inventory(mod_ninja_xpp.build(BUILD))
    feature = inventory.symbols['fm_feature_row_110']
    target = load_target('xt20-211')['symbols']
    node = int(target['menu_node'], 0)
    menu_open = int(target['menu_open'], 0)

    def boot(settings):
        return XppCamera(inventory, tmp_path, catalog=inventory.camera_catalog,
                         card_files={SETTINGS: settings})

    def hidden(camera):
        return bool(camera.word('fm_features_hidden_count'))

    def wait(camera, predicate, label):
        return camera.wait_until(predicate, label, instruction_limit=WAIT)

    def menu_active(camera):
        return bool(camera.board.read_physical(menu_open, 1)[0])

    def assert_next_menu(camera, enabled):
        assert not menu_active(camera)
        probe = camera.symbols['FM_XppFocal_probe']
        opens = camera.word(probe + 4)
        acks = camera.word('xpp_gl_ack_count_record')
        camera._press_menu_key('menu_ok')
        wait(camera, lambda: menu_active(camera), 'the stock menu underneath the selected UI')
        if enabled:
            wait(camera, lambda: camera.word(probe + 4) == opens + 1 and
                 camera.word('xpp_gl_ack_count_record') > acks, 'Focal on the LCD')
        else:
            camera._run(WAIT)
            assert camera.word(probe + 4) == opens
            assert camera.word('xpp_gl_ack_count_record') == acks
            assert menu_active(camera)
        assert camera.word(probe + 16) == 0

    def leave(camera):
        camera._press('shutter_half', [camera._lines['shutter_half']], 30_000_000)
        camera._run(20_000_000)
        wait(camera, lambda: camera.mode() == 3 and not menu_active(camera),
             'shutter closes the menu and returns to REC')

    def persisted(camera, expected, previous):
        def idle():
            return (camera.mode() == 3 and not menu_active(camera)
                    and camera.board.read_physical(int(target['ui_capture_state'], 0), 1)[0] in (0, 2)
                    and camera.board.read_physical(int(target['ui_capture_block'], 0), 1) == b'\x00'
                    and camera.board.read_physical(int(target['raw_backup_flag'], 0), 1) == b'\x00')

        # A half-press can leave the menu before the capture state returns
        # to idle. The settings writer starts its save only after both.
        camera.wait_until(idle, 'the settings writer to reach idle REC',
                          instruction_limit=1_000_000_000)

        def saved():
            try:
                current = camera.card_file(SETTINGS)
                document = json.loads(current)
            except (CardBusy, InvalidFile, json.JSONDecodeError):
                return None
            keys = document.get('mods', {}).get('hidden')
            if current != previous and keys is not None and (FOCAL in keys) == expected:
                return current
            return None

        return camera.wait_until(saved, 'SETTINGS.JSN containing the committed feature state',
                                 instruction_limit=1_000_000_000)

    def select_feature(camera):
        def table():
            return camera.word(node)

        def cursor():
            return camera.word(node + 8)

        def rows():
            pointer = camera.word(table() + 16)
            result = []
            for index in range(64):
                row = struct.unpack('<II', camera.board.read_physical(pointer + 8 * index, 8))
                if row[0] == ROW_END:
                    return result
                result.append(row)
            raise AssertionError(f'Unterminated native rows for table {table():#x}')

        def select(value, column):
            native_rows = rows()
            index, = (i for i, row in enumerate(native_rows) if row[column] == value)
            source = table()
            for _ in range(len(native_rows) + 3):
                position = cursor()
                if position == index:
                    return
                if source == TAB_LIST:
                    count = len(native_rows)
                    up = (position - index) % count < (index - position) % count
                else:
                    up = position > index
                control = MENU_CONTROLS['up' if up else 'down']
                try:
                    camera.set_input(control, 'pressed')
                finally:
                    camera.set_input(control, 'released')
                camera._run(15_000_000)
                assert table() == source
            raise AssertionError((hex(source), cursor(), index, native_rows))

        def enter(value, column, destination):
            select(value, column)
            camera._press_menu_key('right')
            wait(camera, lambda: table() == destination, f'native table {destination:#x}')

        if not menu_active(camera):
            camera._press_menu_key('menu_ok')
            wait(camera, lambda: menu_active(camera), 'a native menu')
        if table() not in (TAB_LIST, SETUP):
            camera._press_menu_key('left')
            wait(camera, lambda: table() == TAB_LIST, 'the native tab rail')
        if table() == TAB_LIST:
            enter(SETUP, 1, SETUP)
        enter(USER_SETTING, 1, USER_SETTING)
        for name in ('fujimod_page_item', 'fm_features_shooting_row'):
            owner = inventory.symbols[name]
            enter(camera.mod_menu.row_key(owner), 0, camera.mod_menu.table(owner))
        select(camera.mod_menu.row_key(feature), 0)

    def toggle(camera, expected):
        camera._press_menu_key('right')
        wait(camera, lambda: hidden(camera) == expected, 'FOCALIZED UI toggle')

    # Keep the stock FEATURE DISPLAY page open across both presses. Enabling
    # Focal applies at the next menu entry, so it cannot take over this page.
    initial = b'{"mods":{"hidden":[110]}}'
    camera = boot(initial)
    try:
        wait(camera, lambda: hidden(camera), 'the initial OFF state')
        select_feature(camera)
        toggle(camera, False)
        toggle(camera, True)
        leave(camera)
        assert_next_menu(camera, False)
        leave(camera)
        off = persisted(camera, True, initial)
    finally:
        camera.board.close()

    camera = boot(off)
    try:
        wait(camera, lambda: hidden(camera), 'the saved OFF state')
        assert_next_menu(camera, False)
        select_feature(camera)
        toggle(camera, False)
        leave(camera)
        assert_next_menu(camera, True)
        leave(camera)
        on = persisted(camera, False, off)
    finally:
        camera.board.close()

    camera = boot(on)
    try:
        assert_next_menu(camera, True)
    finally:
        camera.board.close()
