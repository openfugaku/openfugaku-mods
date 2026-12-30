"""Compare stock X-T20 child tables with Focal and follow native row states."""
import json
import os
import struct
import sys
from pathlib import Path

from PIL import Image
import pytest

from decomp.tools import mod_ninja_xpp
from decomp.mods.focalized_ui.tests.test_xt20_image_size_native import SETTINGS_BANK
from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import Menu, open_sections
from decomp.mods.focalized_ui.tests.xt20_stock_tabs import STOCK_TABS
from tools import firmware_registry as registry
from tools.focalized_ui.observation import read_observation
from tools.sd_boot import xpp_mods
from tools import stock_facts

MOD = registry.ROOT / 'decomp/mods/focalized-ui'
STOCK_MOD = registry.ROOT / 'decomp/mods/fujimod'
BUILD = mod_ninja_xpp.Request((MOD,), target='xt20-211', mode='image')
STOCK_BUILD = mod_ninja_xpp.Request((STOCK_MOD,), target='xt20-211', mode='image')
pytestmark = [pytest.mark.ninja_build(BUILD), pytest.mark.ninja_build(STOCK_BUILD), pytest.mark.slow,
              pytest.mark.focalized_ui_cpu_seconds(1500), pytest.mark.timeout(1200)]
WIDTH, HEIGHT = 720, 480
LCD_LAG = 320_000_000
ROW_END = 0x7ffffffe
TABLES = ((184, 46), (241, 51))  # IMAGE SIZE values; USER SETTING section


def test_xt20_stock_child_lists_follow_native_rows(tmp_path: Path):
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition

    root = registry.ROOT
    target = xpp_mods.load_target('xt20-211')
    target_symbols = {name: int(value, 0) for name, value in target['symbols'].items()}
    firmware = registry.load('xt20-211')
    facts = json.loads(stock_facts.firmware_file(firmware, 'facts.json').read_text())['facts']
    screenshot_dir = Path(os.environ.get('FOCALIZED_REVIEW_OUTPUT', tmp_path))
    screenshot_dir.mkdir(parents=True, exist_ok=True)
    mappings = []
    helper_path = root / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py'
    from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera
    del sys.path[0]

    def capture_menu_screens(stock_only: bool):
        active_build = mod_ninja_xpp.build(STOCK_BUILD if stock_only else BUILD)
        active_manifest = json.loads((active_build / 'manifest.json').read_text())
        active_symbols = {name: int(value, 0) for name, value in active_manifest['symbols'].items()}
        active_symbols.update(target_symbols)
        if stock_only:
            assert 'FM_XppFocal_probe' not in active_symbols, 'stock reference build includes Focal'
        else:
            assert 'FM_XppFocal_probe' in active_symbols, 'Focal build lacks its runtime probe'
        card = tmp_path / ('sd-card-stock' if stock_only else 'sd-card-focal')
        xpp_mods.compose_card('xt20-211', active_build, card)
        definition, assets, options = card_definition(
            resolve_boot('xt20-211'), (card / 'ffboot.bin').read_bytes(),
            storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'},
            card_files=STOCK_TABS)
        prefix = 'stock' if stock_only else 'focal'
        with make_board(definition, assets) as board:
            board.set_execution_policy('exact')
            camera = Camera(board, facts, options['xpp_adc']['samples'])
            camera.focus_manual()
            camera.run(350_000_000)
            menu_open_address = active_symbols['menu_open']
            node_address = active_symbols['menu_node']
            state_address = active_symbols.get('FM_XppFocal_menuState')
            probe_address = active_symbols.get('FM_XppFocal_probe')
            layout_address = active_symbols.get('FM_FocalHost_layoutFailures')

            def word(address):
                return struct.unpack('<I', board.read_physical(address, 4))[0]

            def native():
                node = board.read_physical(node_address, 28)
                table = struct.unpack_from('<I', node, 0)[0]
                key = struct.unpack_from('<H', node, 4)[0]
                raw_row = struct.unpack_from('<I', node, 8)[0]
                header = board.read_physical(table, 28) if table else bytes(28)
                index, property_id = struct.unpack_from('<HH', header, 0)
                table_id = struct.unpack_from('<I', header, 24)[0]
                return table, key, raw_row, index, property_id, table_id

            def state():
                return struct.unpack('<11I', board.read_physical(state_address, 44)) if state_address else ()

            def check_runtime():
                assert board.failure is None, board.failure
                if not stock_only:
                    error = word(probe_address + 16)
                    assert error == 0, ('Focal runtime error', error, native(), state())
                    failures = word(layout_address)
                    assert failures == 0, ('Focal layout failures', failures, native(), state())

            def until(predicate, label, limit=100):
                for _ in range(limit):
                    check_runtime()
                    if predicate():
                        return
                    camera.run(5_000_000)
                    assert board.failure is None, (label, board.failure)
                raise AssertionError((label, native(), state()))

            def rows_pointer(table):
                return word(table + 16)

            def table_id(table):
                return word(table + 24) if table else 0

            def table_raw_rows(table):
                pointer = rows_pointer(table)
                for index in range(64):
                    key = word(pointer + index * 8)
                    if key == ROW_END:
                        return index
                raise AssertionError(('unterminated stock table', hex(table)))

            def table_children(table):
                pointer = rows_pointer(table)
                result = []
                for index in range(table_raw_rows(table)):
                    key = word(pointer + index * 8)
                    child = word(pointer + index * 8 + 4)
                    if child:
                        result.append((index, key, table_id(child)))
                return result

            def table_row_for_child(table, wanted):
                pointer = rows_pointer(table)
                children = []
                for index in range(table_raw_rows(table)):
                    child = word(pointer + index * 8 + 4)
                    child_id = table_id(child)
                    if child:
                        children.append((index, word(pointer + index * 8), child_id))
                        if child_id == wanted:
                            return index
                raise AssertionError(('stock child table missing', wanted, hex(table), children))

            def move_to(raw_row):
                for _ in range(65):
                    current = native()[2]
                    if current == raw_row:
                        return
                    before = native()
                    camera.press('DOWN', after=30_000_000)
                    until(lambda: native() != before, f'move stock cursor to row {raw_row}')
                raise AssertionError(('stock cursor did not reach row', raw_row, native()))

            def capture_stock_child(child_id, parent_row):
                raw_count = word(node_address + 24)
                raw_node = board.read_physical(node_address, 32 + raw_count)
                raw_row = struct.unpack_from('<I', raw_node, 8)[0]
                statuses = raw_node[32:32 + raw_count]
                visible_count = sum(status != 3 for status in statuses)
                visible_cursor = sum(status != 3 for status in statuses[:raw_row])
                mappings.append(dict(mode=prefix, table=child_id, parent_row=parent_row,
                                     raw_rows=raw_count,
                                     visible_rows=visible_count, raw_cursor=raw_row,
                                     visible_cursor=visible_cursor,
                                     hidden_rows=[index for index, status in enumerate(statuses)
                                                  if status == 3],
                                     children=table_children(native()[0])))
                (screenshot_dir / 'menu-mappings.json').write_text(
                    json.dumps(mappings, indent=2) + '\n')
                assert raw_count > 0 and raw_row < raw_count, (child_id, raw_count, raw_row)
                assert statuses[raw_row] != 3, (child_id, raw_row, statuses)

                # Stock may retain the last published sequence while setup
                # changes UI mode; run the graph forward and retain its LCD.
                camera.run(LCD_LAG)
                Image.frombytes('RGBA', (WIDTH, HEIGHT), camera.frame[3]).save(
                    screenshot_dir / f'{prefix}-{child_id}.png')

                before = native()
                # USER SETTING starts stock repeat during the ordinary hold.
                # Use a single physical step for the cursor comparison.
                hold = 4_000_000 if child_id == 241 else 15_000_000
                for _ in range(3):
                    camera.press('DOWN', hold=hold, after=40_000_000)
                    if native() != before:
                        break
                until(lambda: native() != before, f'stock moves in child table {child_id}')
                moved_count = word(node_address + 24)
                moved = board.read_physical(node_address, 32 + moved_count)
                moved_raw = struct.unpack_from('<I', moved, 8)[0]
                moved_statuses = moved[32:32 + moved_count]
                moved_visible = sum(status != 3 for status in moved_statuses[:moved_raw])
                assert native()[1] == child_id and moved_statuses[moved_raw] != 3, native()
                mappings[-1].update(next_raw=moved_raw, next_visible=moved_visible)
                (screenshot_dir / 'menu-mappings.json').write_text(
                    json.dumps(mappings, indent=2) + '\n')

            def focal_shot(child_id):
                camera.run(LCD_LAG)
                assert camera.pixel(400, 4) == (30, 30, 32), (child_id, camera.pixel(400, 4))
                assert word(probe_address + 12) == 1, ('Focal page inactive', child_id, state())
                assert word(probe_address + 42 * 4) == 0, ('Focal page hidden', child_id, state())
                lcd = dict(json.loads(board.native.device_states('xpp-display-output'))[0]['words'])
                assert lcd.get(0x230) and lcd.get(0x320) == 304, (child_id, lcd)
                check_runtime()
                camera.save(screenshot_dir / f'{prefix}-{child_id}.png')

            def capture_focal_children():
                menu = Menu(camera, active_symbols)
                menu.goto_tab(0)
                size, user = mappings
                menu.select(size['parent_row'])
                iq_table = native()[0]
                menu.press('EXE_M')

                def picker():
                    return read_observation(board, active_symbols, complete=False)

                # Focal draws the stock options while stock stays on I.Q.
                until(lambda: (seen := picker()) and seen.picker, 'Focal IMAGE SIZE picker')
                seen = picker()
                assert seen.options_listed == size['visible_rows'], (seen.options_listed, size)
                assert seen.option_index == size['visible_cursor'], (seen.option_index, size)
                assert native()[0] == iq_table
                focal_shot(size['table'])
                menu.press('DOWN')
                until(lambda: (seen := picker()) and seen.option_index == size['next_visible'],
                      'move Focal IMAGE SIZE')
                menu.press('EXE_M')

                def applied_size():
                    seen = picker()
                    stored = list(board.read_physical(SETTINGS_BANK + 0x11b, 2))
                    return seen and not seen.picker and stored == size['stored']

                until(applied_size, 'apply Focal IMAGE SIZE')

                # USER SETTING is a section of the shared tree with stock row identities.
                menu.goto_tab(5)
                open_sections(menu, ((user['parent_row'], user['table']),))
                model = state()
                assert model[7:11] == (user['table'], 1, user['raw_cursor'], user['raw_rows']), model
                assert model[1] == user['visible_cursor'] and model[4] == user['visible_rows'], model
                focal_shot(user['table'])
                menu.press('DOWN')
                until(lambda: state()[9] == user['next_raw'], 'move Focal USER SETTING')
                assert state()[1] == user['next_visible'], state()

            camera.press('EXE_M', after=40_000_000)
            until(lambda: word(menu_open_address) == 1 and native()[1] in (0, 46),
                  'open stock menu on the tab list or IMAGE QUALITY')
            if not stock_only:
                until(lambda: word(probe_address + 12) == 1, 'Focal page opens')
                capture_focal_children()
                return

            for child_id, parent_id in TABLES:
                table, key, _ = native()[:3]
                if key == 0:
                    tab_row = table_row_for_child(table, parent_id)
                    move_to(tab_row)
                    camera.press('RIGHT', after=40_000_000)
                    until(lambda: native()[1] == parent_id, f'enter stock tab {parent_id}')
                elif key != parent_id:
                    raise AssertionError(('expected tab list', native()))
                parent_table = native()[0]
                parent_row = table_row_for_child(parent_table, child_id)
                move_to(parent_row)
                camera.press('EXE_M', after=40_000_000)
                until(lambda: native()[1] == child_id, f'open stock table {child_id}')
                capture_stock_child(child_id, parent_row)
                if child_id == 184:
                    # DOWN above selects the next IMAGE SIZE option. Native OK
                    # applies it through stock and returns to the tab table.
                    camera.press('EXE_M', after=40_000_000)
                    until(lambda: native()[1] != child_id, 'stock applies IMAGE SIZE option')
                    assert native()[1] == parent_id, (native(), parent_id)
                    mappings[-1]['stored'] = list(board.read_physical(SETTINGS_BANK + 0x11b, 2))

                # Leave the child and tab with native BACK input; table-parent
                # pointers come from the stock headers, so no cursor is written.
                while native()[1] == child_id:
                    before = native()
                    camera.press('DISP_B', after=40_000_000)
                    until(lambda: native() != before, f'back from child table {child_id}')
                while native()[1] == parent_id:
                    before = native()
                    camera.press('LEFT', after=40_000_000)
                    until(lambda: native() != before, f'back to stock tab list from {parent_id}')
                until(lambda: native()[1] == 0, 'return to stock tab list')

    capture_menu_screens(True)
    capture_menu_screens(False)
    (screenshot_dir / 'menu-mappings.json').write_text(json.dumps(mappings, indent=2) + '\n')
