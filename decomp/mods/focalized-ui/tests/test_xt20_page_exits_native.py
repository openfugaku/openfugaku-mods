"""The X-T20 Focal page on the shutter and PLAY, with stock's menu beneath.

Both keys go on to stock and the page follows stock's menu (option B): S1
makes stock leave its menu in REC and PLAY makes it leave for playback; the
page closes with it each time.
Split from test_xt20_page_native.py for the 60 CPU second Focalized UI
limit. Emulator evidence only."""
import importlib.util
import json
from pathlib import Path
import struct
import tempfile

from PIL import Image
import pytest

from decomp.mods.lib.tests import modtest
from tools import firmware_registry as registry
from tools import stock_facts

MOD = registry.ROOT / 'decomp/mods/focalized-ui'
pytestmark = [pytest.mark.slow,
              pytest.mark.focalized_ui_cpu_seconds(75), pytest.mark.timeout(1200)]
PROBE_FIELDS = (
    'registered opens closes active error focused key_events last_key last_phase last_mode '
    'last_press_serial last_press_key last_press_phase last_release_serial last_release_key '
    'last_release_phase control_events last_control_serial last_control_key last_control_phase '
    'last_control_consumed last_control_press_serial last_control_press_key '
    'last_control_press_phase last_control_press_consumed last_control_release_serial '
    'last_control_release_key last_control_release_phase last_control_release_consumed '
    'closed_consumed sound_returns step_open root_steps language_id '
    'key_results last_consumed quick_menu_consumed capture_passes playback_passes'
).split()
WIDTH, HEIGHT = 720, 480
# Stock row counts of IMAGE QUALITY, AF/MF, SHOOTING, FLASH, MOVIE and SET UP.
STOCK_ROWS = [18, 16, 10, 6, 7, 7]
# The modeled LCD shows the UI about 300M instructions later.
LCD_LAG = 320_000_000


def test_xt20_page_leaves_to_stock_on_shutter_and_play():
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition
    from tools.sd_boot.xpp_mods import compose_card, load_target

    root = registry.ROOT
    parent = root / 'out/focal-backend/xt20-page-exits'
    parent.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix='exits-', dir=parent))
    build = modtest.shared('xt20-211-tests')
    manifest = json.loads((build / 'manifest.json').read_text())
    symbols = {name: int(value, 0) for name, value in manifest['symbols'].items()}
    compose_card('xt20-211', build, output / 'sd-card')
    ffboot = (output / 'sd-card/ffboot.bin').read_bytes()
    definition, assets, options = card_definition(resolve_boot('xt20-211'), ffboot,
        storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'},
        card_files={'FUJIMOD/SETTINGS.JSN': b'{"ui":{"grouped_shooting_menu":true}}'})
    target = load_target('xt20-211')
    mode_address = int(target['symbols']['ui_mode'], 0)
    menu_open_address = int(target['symbols']['menu_open'], 0)
    firmware_entry = registry.load('xt20-211')
    report = dict(firmware_sha256=manifest['firmware_sha256'], steps=[])

    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        from emulator.viewer.camera_catalog import CameraCatalog
        from emulator.viewer.xpp.walkthrough import gpio_lines
        _, FOCUS = gpio_lines(CameraCatalog.load('xt20-211').data['inputs'])
        for bank, bit, high in FOCUS['mf']:
            board.native.xpp_gpio_input('gpio', bank, bit, high)

        def state(label):
            raw = board.read_physical(symbols['FM_XppFocal_probe'], 4 * len(PROBE_FIELDS))
            lcd = dict(json.loads(board.native.device_states('xpp-display-output'))[0]['words'])
            now = dict(label=label,
                       probe=dict(zip(PROBE_FIELDS, struct.unpack(f'<{len(PROBE_FIELDS)}I', raw))),
                       ui_mode=board.read_physical(mode_address, 1)[0],
                       stock_menu=board.read_physical(menu_open_address, 1)[0],
                       stock_menu_skips=struct.unpack('<I', board.read_physical(
                           symbols['FM_XppFocal_stockMenuSkips'], 4))[0],
                       focal_acks=struct.unpack('<I', board.read_physical(
                           symbols['xpp_gl_ack_count_record'], 4))[0],
                       focal_window=lcd.get(0x230, 0) if lcd.get(0x320, 0) == 304 else 0,
                       focal_row_skip=lcd.get(0x320, 0),
                       lcd_flags=lcd.get(0x20c, 0), lower_window_base=lcd.get(0x23c, 0),
                       layout_failures=struct.unpack('<I', board.read_physical(
                           symbols['FM_FocalHost_layoutFailures'], 4))[0])
            report['steps'].append(now)
            return now

        helper_path = root / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py'
        spec = importlib.util.spec_from_file_location('exits_xt20_camera', helper_path)
        helper = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(helper)
        facts = json.loads(stock_facts.firmware_file(firmware_entry, 'facts.json').read_text())['facts']
        camera = helper.Camera(board, facts, options['xpp_adc']['samples'])

        def until(predicate, label, limit=80):
            for _ in range(limit):
                now = state(label)
                assert now['layout_failures'] == 0, now
                if predicate(now):
                    return now
                camera.run(5_000_000)
                assert board.failure is None, board.failure
            raise AssertionError(f'{label}: {report["steps"][-1]}')

        def change_covered_tab():
            # The grouped menu steers the stock table beneath the Focal rail.
            # Entering the rows commits the steer immediately.
            def focus():
                return struct.unpack('<4I', board.read_physical(
                    symbols['FM_XppFocal_menuState'], 16))

            camera.press('LEFT', after=30_000_000)
            until(lambda _: focus()[3] == 1, 'focus rail')
            old_tab = focus()[0]
            before = state('ready')['stock_menu_skips']
            camera.press('DOWN', after=30_000_000)
            until(lambda _: focus()[0] != old_tab and focus()[3] == 1, 'change rail tab')
            camera.press('RIGHT', after=30_000_000)
            until(lambda _: focus()[3] == 0, 'enter rail tab')
            until(lambda s: s['stock_menu_skips'] > before, 'covered stock redraw skipped')

        try:
            camera.run(350_000_000)
            assert board.read_physical(mode_address, 1) == b'\x03'
            # Grouped steering only starts after the seeded preference is applied.
            ui_settings_io = symbols['FM_XppFocal_uiSettings'] + 32
            until(lambda _: camera.word(ui_settings_io + 40) == 1,
                  'grouped menu setting applied', limit=200)

            camera.press('EXE_M', after=40_000_000)
            until(lambda s: s['probe']['active'] == 1 and s['stock_menu'] == 1, 'open')
            now = until(lambda s: s['focal_window'] and s['focal_row_skip'] == 304
                        and s['focal_acks'], 'open window')
            # Focal takes stock's own window 0. On the camera a lower window covers a
            # higher one, so a frame in window 3 sits beneath stock's full-screen OSD
            # window and is hidden wherever that is not clear: only window 0 is enabled
            # and no other window of the group is given a source.
            assert now['lcd_flags'] & 0xffff == 1 and now['lower_window_base'] == 0, now
            change_covered_tab()
            # S1 (half press) goes on to stock, which leaves its menu: so does the page.
            board.native.xpp_gpio_input('gpio', 0, 0, False)
            board.write_physical(helper.POLL_COUNTER, (8).to_bytes(4, 'little'))
            try:
                camera.run(15_000_000)
            finally:
                board.native.xpp_gpio_input('gpio', 0, 0, True)
                board.write_physical(helper.POLL_COUNTER, (8).to_bytes(4, 'little'))
            # Key reports can arrive a step late: wait for S1's.
            until(lambda s: s['probe']['capture_passes'] == 1, 'S1', limit=120)
            now = until(lambda s: s['probe']['active'] == 0 and s['stock_menu'] == 0, 'S1 closes')
            assert now['ui_mode'] == 3 and now['probe']['closes'] == 1, now
            until(lambda s: not s['focal_window'] and not s['focal_row_skip'], 'S1 retires window')

            # Reopen once stock is back on its REC screen; PLAY: the page closes
            # and stock switches to playback.
            camera.run(300_000_000)
            previous_acks = state('closed')['focal_acks']
            camera.press('EXE_M', after=40_000_000)
            until(lambda s: s['probe']['active'] == 1 and s['stock_menu'] == 1, 'reopen')
            until(lambda s: s['focal_window'] and s['focal_row_skip'] == 304
                  and s['focal_acks'] > previous_acks, 'reopen window')
            change_covered_tab()
            camera.press('K_PLAY', after=60_000_000)
            now = until(lambda s: s['probe']['active'] == 0 and s['ui_mode'] == 4, 'PLAY')
            assert now['probe']['closes'] == 2 and now['probe']['playback_passes'] == 1, now
            assert now['stock_menu'] == 0, now
            until(lambda s: not s['focal_window'] and not s['focal_row_skip'], 'PLAY retires window')
            camera.press('K_PLAY', after=100_000_000)
            now = until(lambda s: s['ui_mode'] == 3, 'back to REC')
            assert now['probe']['opens'] == 2 and now['probe']['active'] == 0, now
            assert now['probe']['error'] == 0, now
        finally:
            (output / 'receipt.json').write_text(json.dumps(report, indent=2) + '\n')
