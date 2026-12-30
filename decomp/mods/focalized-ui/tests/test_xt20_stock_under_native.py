"""Option B on the X-T20: stock's menu open beneath the Focal page.

MENU opens the page and goes on to stock, whose menu opens underneath; the
page covers it and takes the keys. BACK follows the stock menu's navigation
out, and the shutter and PLAY close both. Emulator evidence only."""
import importlib.util
import json
from pathlib import Path
import struct
import tempfile

from PIL import Image
import pytest

from decomp.mods.focalized_ui.tests.xt20_image_request import image_request
from decomp.tools import mod_ninja_xpp
from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import Menu
from decomp.mods.focalized_ui.tests.xt20_stock_tabs import STOCK_TABS
from tools import firmware_registry as registry
from tools import stock_facts

MOD = registry.ROOT / 'decomp/mods/focalized-ui'
# Recipes retains the native directory reader named in Cardio's audit.
BUILD = image_request(MOD, MOD.parent / 'recipes')
pytestmark = [pytest.mark.ninja_build(BUILD), pytest.mark.slow, pytest.mark.timeout(1200)]
PROBE = 'registered opens closes active error'.split()
WIDTH, HEIGHT = 720, 480
# Stock row counts of IMAGE QUALITY, AF/MF, SHOOTING, FLASH, MOVIE and SET UP.
STOCK_ROWS = [18, 16, 10, 6, 7, 7]
# Word index of FM_XppFocalProbe.hidden (xpp/root.c).
PROBE_HIDDEN = 42
# input_display_mode of the display that lists the shooting settings.
SETTINGS_DISPLAY = 5


@pytest.mark.parametrize('malformed_film', [False, True], ids=['healthy', 'malformed-film'])
def test_xt20_stock_menu_opens_beneath_the_page(malformed_film):
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition
    from tools.sd_boot.xpp_mods import compose_card, load_target

    root = registry.ROOT
    parent = root / 'out/focal-backend/xt20-stock-under'
    parent.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix='under-', dir=parent))
    build = mod_ninja_xpp.build(BUILD)
    manifest = json.loads((build / 'manifest.json').read_text())
    target = load_target('xt20-211')
    symbols = {name: int(value, 0) for name, value in
               (target['symbols'] | manifest['symbols']).items()}
    compose_card('xt20-211', build, output / 'sd-card')
    ffboot = (output / 'sd-card/ffboot.bin').read_bytes()
    definition, assets, options = card_definition(resolve_boot('xt20-211'), ffboot,
        storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'},
        card_files=STOCK_TABS)
    mode_address = int(target['symbols']['ui_mode'], 0)
    menu_open_address = int(target['symbols']['menu_open'], 0)
    firmware_entry = registry.load('xt20-211')
    report = dict(firmware_sha256=manifest['firmware_sha256'], steps=[])

    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')

        def probe():
            raw = board.read_physical(symbols['FM_XppFocal_probe'], 4 * len(PROBE))
            return dict(zip(PROBE, struct.unpack(f'<{len(PROBE)}I', raw)))

        def quality():
            w = struct.unpack('<31I', board.read_physical(symbols['Focalized_xt20QualityProbe'], 124))
            return dict(page=w[2], choice_index=w[8], choice_key=w[9],
                        wb_row=w[19], film_row=w[20], wb=w[23], film=w[24])

        def probe_words(count):
            return struct.unpack(f'<{count}I',
                                 board.read_physical(symbols['FM_XppFocal_probe'], 4 * count))

        def state(label):
            now = dict(label=label, page=probe(),
                       stock_menu=board.read_physical(menu_open_address, 1)[0],
                       ui_mode=board.read_physical(mode_address, 1)[0],
                       toolkit=probe_pointer('FM_FocalHost__toolkit'),
                       leases=probe_pointer('FM_FocalHostXpp_leasesHeld'),
                       lease_refusals=probe_pointer('FM_FocalHostXpp_leaseRefusals'),
                       hidden=probe_words(PROBE_HIDDEN + 1)[PROBE_HIDDEN],
                       gl_hides=probe_pointer('xpp_gl_hide_count_record'),
                       gl_state=probe_pointer('xpp_gl_state_record'),
                       gl_closes=probe_pointer('xpp_gl_close_count_record'),
                       runtime_status=struct.unpack('<4I', board.read_physical(
                           symbols['FM_FocalHostStatus'], 16)),
                       layout_failures=probe_pointer('FM_FocalHost_layoutFailures'))
            report['steps'].append(now)
            return now

        def probe_pointer(name):
            return int.from_bytes(board.read_physical(symbols[name], 4), 'little')

        helper_path = root / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py'
        spec = importlib.util.spec_from_file_location('under_xt20_camera', helper_path)
        helper = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(helper)
        facts = json.loads(stock_facts.firmware_file(firmware_entry, 'facts.json').read_text())['facts']
        camera = helper.Camera(board, facts, options['xpp_adc']['samples'])
        camera.focus_manual()
        menu = Menu(camera, symbols)

        def until(predicate, label, limit=80):
            for _ in range(limit):
                now = state(label)
                assert now['layout_failures'] == 0, now
                if predicate(now):
                    return now
                camera.run(5_000_000)
                assert board.failure is None, board.failure
            raise AssertionError(f'{label}: {report["steps"][-1]}')

        def shot(name, ready=None):
            if ready is not None:
                before = camera.frame[0] if camera.frame else 0
                until(lambda s: ready(s) and camera.frame and camera.frame[0] > before, name)
            assert probe_pointer('FM_FocalHost_layoutFailures') == 0, name
            Image.frombytes('RGBA', (WIDTH, HEIGHT), camera.frame[3]).save(output / f'{name}.png')

        def focal_presented(state):
            laid_out, requested, presented, _ = state['runtime_status']
            return laid_out == requested == presented > 0

        def gl_closed(state):
            return state['toolkit'] == 0 and state['gl_state'] == 0

        try:
            camera.run(350_000_000)
            assert board.read_physical(mode_address, 1) == b'\x03'
            assert probe_pointer('FM_FocalHost__toolkit') == 0
            if malformed_film:
                # In this board's RAM, remove one noncurrent Film Simulation
                # caption. Stock still draws its picker with a blank caption,
                # while Focal's dedicated picker rejects the incomplete data.
                resources = int(target['symbols']['recmenu_fsim_resources'], 0)
                caption = resources + 48 + 8  # second resource's value caption
                assert camera.word(caption)
                board.write_physical(caption, bytes(4))
            shot('rec')

            camera.press('EXE_M', after=40_000_000)
            now = until(lambda s: s['page']['active'] == 1 and s['stock_menu'] == 1, 'open both')
            assert now['page']['error'] == 0, now
            shot('page-over-stock', focal_presented)
            assert probe_pointer('FM_FocalHost__toolkit') != 0
            # The atlas pixels are the page's only graphics-pool lease.
            assert probe_pointer('FM_FocalHostXpp_leasesHeld') == 1

            # FILM SIMULATION: its choices, the next film, OK. Stock's menu
            # beneath the picker stays open while the stock setter applies it.
            film_before = quality()['film']
            film_row = quality()['film_row']
            menu.goto_tab(0)
            menu.select(film_row)
            camera.press('EXE_M', after=40_000_000)
            if malformed_film:
                node = int(target['symbols']['menu_node'], 0)
                film_table = int(target['symbols']['recmenu_fsim_table'], 0)
                now = until(lambda s: camera.word(node) == film_table and s['hidden'] == 1 and
                            s['gl_hides'] > 0 and s['toolkit'] != 0,
                            'stock film picker owns the display')
                assert now['page']['active'] == 1 and now['page']['error'] == 0, now
                assert quality()['page'] == 0
                assert camera.word(symbols['Focalized_xt20QualityProbe'] + 4) == 15
                shot('stock-film-fallback', lambda s: s['hidden'] == 1)
                camera.press('DISP_B', after=40_000_000)
                until(lambda s: s['hidden'] == 0 and menu.focus()[:4] == (0, 0, 0, film_row),
                      'Focal returns to Film Simulation row')
            else:
                until(lambda s: quality()['page'] == 2 and focal_presented(s),
                      'film choices presented')
                # Observe the native writer as well as the frame acknowledgment.
                # If scanout lands inside event 2, a stock buffer written even
                # briefly here can replace the visible picker for one frame.
                address = symbols['report_lcd_output_registers'] + 0x230
                board.native.transaction_watch_begin([(address, address + 4)], 8192)
                try:
                    camera.press('DOWN', after=30_000_000)
                finally:
                    transactions = json.loads(board.native.transaction_watch_end())
                assert transactions['omitted'] == 0
                committed = [row['value'] for row in transactions['transactions']
                             if row['operation'] == 'write']
                assert committed, transactions
                # Native output-1 OSD buffers, observed on X-T20 2.11 in
                # a trace of VGLIB completions.
                assert not {0x354D000, 0x384D000}.intersection(committed), committed
                target_film = until(lambda s: quality()['choice_key'] != film_before,
                                    'next film') and quality()['choice_key']
                camera.press('EXE_M', after=40_000_000)
                now = until(lambda s: quality()['page'] == 0 and quality()['film'] == target_film,
                            'film applied')
                applies = struct.unpack('<2I', board.read_physical(symbols['FM_XppFocal_applies'], 8))
                report['film'] = dict(before=film_before, target=target_film, applies=applies)
                assert applies == (0, 1), applies
                assert now['stock_menu'] == 1 and now['page']['active'] == 1, now
                shot('film-applied', focal_presented)

            # BACK restores the opening preset and returns to I.Q.
            wb_row = quality()['wb_row']
            menu.select(wb_row)
            camera.press('EXE_M', after=40_000_000)
            until(lambda s: quality()['page'] == 1, 'white balance choices')
            wb_before = quality()['wb']
            choice = quality()['choice_index']
            camera.press('DOWN', after=30_000_000)
            until(lambda s: quality()['choice_index'] != choice, 'next white balance')
            assert quality()['choice_key'] != wb_before
            camera.press('DISP_B', after=40_000_000)
            until(lambda s: quality()['page'] == 0 and s['toolkit'] != 0, 'leave white balance')
            assert quality()['wb'] == wb_before
            if malformed_film:
                return

            camera.press('DISP_B', after=40_000_000)
            if board.read_physical(menu_open_address, 1) == b'\x01':
                # From an I.Q. row, BACK can focus the tab rail first.
                camera.press('DISP_B', after=40_000_000)
            now = until(lambda s: s['page']['active'] == 0 and s['stock_menu'] == 0, 'back closes both')
            assert now['ui_mode'] == 3, now
            shot('after-back', gl_closed)
            assert probe_pointer('FM_FocalHost__toolkit') == 0
            assert probe_pointer('FM_FocalHostXpp_leasesHeld') == 0

            # DISP to the settings display, which posts notifications during the hold.
            for _ in range(6):
                if board.read_physical(symbols['input_display_mode'], 1)[0] == SETTINGS_DISPLAY: break
                camera.press('DISP_B', after=120_000_000)
            assert board.read_physical(symbols['input_display_mode'], 1)[0] == SETTINGS_DISPLAY
            # MENU/OK held until the page has stopped waiting for stock's menu, which
            # opens on the release: the page still opens over it.
            def hold_past_the_wait(*_):
                waited = False
                for _ in range(60):
                    camera.run(10_000_000)
                    pending = probe_pointer('xpp_focal_pending')
                    if waited and not pending: return
                    waited |= bool(pending)
                raise AssertionError('the wait for the menu did not end during the hold')
            camera._hold_key = hold_past_the_wait
            try:
                camera.press('EXE_M', after=40_000_000)
            finally:
                del camera._hold_key
            until(lambda s: s['page']['active'] == 1 and s['stock_menu'] == 1, 'a held press reopens both')
            camera.press('K_PLAY', after=60_000_000)
            now = until(lambda s: s['page']['active'] == 0 and s['ui_mode'] == 4, 'play')
            report['after_play'] = now
            shot('after-play', gl_closed)
            now = state('after-play storage release')
            assert now['toolkit'] == 0 and now['gl_state'] == 0, now
            # The atlas lease goes back once GL is released, which can be after
            # stock committed PLAY; a refused release keeps its handle (counted)
            # until REC (test_xt20_storage_lease_native).
            assert now['leases'] == now['lease_refusals'], now
        finally:
            (output / 'receipt.json').write_text(json.dumps(report, indent=2) + '\n')
