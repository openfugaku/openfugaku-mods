"""The X-T20 Focal page reopens after a menu session that visited SET UP.

Stock's native heap can grow only about 1.4 MB. Focal keeps its glyph atlas
pixels in a graphics-pool lease, so opening it must leave stock most of that
headroom, and a reopen after the SET UP tab (REC, SETUP_REC, REC) must not
move the heap top. Emulator evidence only: the camera's heap end differs."""
import importlib.util
import json
from pathlib import Path
import struct
import tempfile

from PIL import Image
import pytest

from decomp.mods.focalized_ui.tests.xt20_image_request import image_request
from decomp.tools import mod_ninja_xpp
from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import Menu, open_sections
from tools import firmware_registry as registry
from tools import stock_facts

MOD = registry.ROOT / 'decomp/mods/focalized-ui'
BUILD = image_request(MOD)
pytestmark = [pytest.mark.ninja_build(BUILD), pytest.mark.slow,
              pytest.mark.focalized_ui_cpu_seconds(1500), pytest.mark.timeout(3000)]
# Stock's sbrk limit, just below segment 6, and the heap's arena (newlib).
HEAP_LIMIT = 0x1383d88
HEAP_ARENA = 0xf84db4
OPEN_GROWTH_LIMIT = 0xe0000   # Focal's open may grow the heap top by under 896 KiB
REOPEN_DRIFT_LIMIT = 0x4000   # and a reopen by under 16 KiB
SPARE_AFTER_REOPEN = 0x40000  # stock keeps at least 256 KiB below its limit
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


def test_xt20_page_reopens_after_setup():
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition
    from tools.sd_boot.xpp_mods import compose_card, load_target

    root = registry.ROOT
    parent = root / 'out/focal-backend/xt20-setup-reopen'
    parent.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix='reopen-', dir=parent))
    build = mod_ninja_xpp.build(BUILD)
    manifest = json.loads((build / 'manifest.json').read_text())
    target = load_target('xt20-211')
    symbols = {name: int(value, 0) for name, value in
               (target['symbols'] | manifest['symbols']).items()}
    compose_card('xt20-211', build, output / 'sd-card')
    ffboot = (output / 'sd-card/ffboot.bin').read_bytes()
    definition, assets, options = card_definition(resolve_boot('xt20-211'), ffboot,
        storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'})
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
                       focal_window=lcd.get(0x23c, 0) if lcd.get(0x20c, 0) & 0x1000 else 0,
                       focal_row_skip=lcd.get(0x32c, 0))
            report['steps'].append(now)
            return now

        helper_path = root / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py'
        spec = importlib.util.spec_from_file_location('exits_xt20_camera', helper_path)
        helper = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(helper)
        facts = json.loads(stock_facts.firmware_file(firmware_entry, 'facts.json').read_text())['facts']
        camera = helper.Camera(board, facts, options['xpp_adc']['samples'])
        menu = Menu(camera, symbols)

        def until(predicate, label, limit=80):
            for _ in range(limit):
                now = state(label)
                if predicate(now):
                    return now
                camera.run(5_000_000)
                assert board.failure is None, board.failure
            raise AssertionError(f'{label}: {report["steps"][-1]}')

        def heap(label):
            def W(a): return struct.unpack('<I', board.read_physical(a, 4))[0]
            av = HEAP_ARENA
            top = W(av + 8); top_size = W(top + 4) & ~3
            free = []
            for b in range(2, 128):  # bin 1 holds the top pointer
                head = av + 8 * b - 8; fd = W(av + 8 * b); n = 0
                while fd != head and 0x1000000 <= fd < HEAP_LIMIT and n < 400:
                    free.append(W(fd + 4) & ~3); fd = W(fd + 8); n += 1
            print('HEAP', label, 'top', hex(top), top_size, 'free', sum(free) + top_size,
                  'largest', sorted(free + [top_size], reverse=True)[:4],
                  'leases', W(symbols['FM_FocalHostXpp_leasesHeld']))
            tops[label] = top
            return top

        tops = {}

        try:
            camera.run(350_000_000)
            assert board.read_physical(mode_address, 1) == b'\x03'
            heap('rec')
            camera.press('EXE_M', after=40_000_000)
            until(lambda s: s['probe']['active'] == 1 and s['stock_menu'] == 1, 'open')
            camera.run(300_000_000)
            heap('open')
            menu.goto_tab(5)
            open_sections(menu, ((3, 244),))  # BUTTON/DIAL SETTING
            menu.select(0)                   # EDIT/SAVE QUICK MENU
            menu.press('RIGHT', after=65_000_000)
            until(lambda s: s['ui_mode'] == 5 and s['stock_menu'] == 1 and menu.stock()[0] == 347,
                  'enter the native SET UP editor', 200)
            camera.run(300_000_000)
            heap('setup')
            # A half-press leaves the stock editor and returns to REC.
            board.native.xpp_gpio_input('gpio', 0, 0, False)
            board.write_physical(helper.POLL_COUNTER, (8).to_bytes(4, 'little'))
            try:
                camera.run(15_000_000)
            finally:
                board.native.xpp_gpio_input('gpio', 0, 0, True)
                board.write_physical(helper.POLL_COUNTER, (8).to_bytes(4, 'little'))
            now = until(lambda s: s['ui_mode'] == 3 and s['probe']['active'] == 0
                        and s['stock_menu'] == 0, 'close SET UP and return to REC', 200)
            print('CLOSED', now['ui_mode'], now['probe'])
            camera.run(300_000_000)
            heap('closed')
            assert struct.unpack('<I', board.read_physical(symbols['FM_FocalHostXpp_leasesHeld'], 4))[0] == 0
            assert tops['closed'] - tops['rec'] <= 0x4000, tops
            camera.run(400_000_000)
            camera.press('EXE_M', after=40_000_000)
            now = until(lambda s: s['probe']['opens'] >= 2 and (s['probe']['active'] or s['probe']['error']), 'reopen', 200)
            print('REOPEN', now['ui_mode'], now['probe'])
            camera.run(300_000_000)
            heap('reopened')
            assert now['probe']['error'] == 0 and now['probe']['active'] == 1, now
            grew = tops['open'] - tops['rec']
            assert 0 <= grew <= OPEN_GROWTH_LIMIT, (hex(tops['rec']), hex(tops['open']))
            assert abs(tops['reopened'] - tops['open']) <= REOPEN_DRIFT_LIMIT, tops
            assert HEAP_LIMIT - tops['reopened'] >= SPARE_AFTER_REOPEN, tops
            assert struct.unpack('<I', board.read_physical(symbols['FM_FocalHostXpp_leasesHeld'], 4))[0] == 1
            assert struct.unpack('<I', board.read_physical(symbols['FM_FocalHostXpp_leaseFailures'], 4))[0] == 0
        finally:
            (output / 'receipt.json').write_text(json.dumps(report, indent=2) + '\n')
