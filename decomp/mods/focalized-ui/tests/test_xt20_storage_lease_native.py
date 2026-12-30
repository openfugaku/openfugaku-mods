"""The X-T20 Focal page and its graphics-pool lease.

The glyph atlas pixels are leased from stock's graphics pool. A refused lease
fails the open cleanly (Focal error 104, stock keeps its menu, nothing stays
held, no storage stays reserved), and the next MENU opens the page, also when
something else cleared the failure first. The lease
is back in the pool before stock enters PLAY from every departure tested (menu
open, menu closed, Q menu, PLAY right after MENU): zero at the first
observation of PLAY. Emulator evidence only: the refusal is injected through
FM_FocalHostXpp_faultNextLeases."""
import importlib.util
import json
from pathlib import Path
import struct
import tempfile

from PIL import Image
import pytest

from decomp.mods.focalized_ui.tests.xt20_image_request import image_request
from decomp.tools import mod_ninja_xpp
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


def static_words(elf, *names):
    from elftools.elf.elffile import ELFFile
    with open(elf, 'rb') as stream:
        table = ELFFile(stream).get_section_by_name('.symtab')
        found = [[s['st_value'] for s in table.get_symbol_by_name(name) or ()] for name in names]
    assert all(len(values) == 1 for values in found), dict(zip(names, found))
    return [values[0] for values in found]


def test_xt20_page_retries_after_refused_lease():
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition
    from tools.sd_boot.xpp_mods import compose_card, load_target

    root = registry.ROOT
    parent = root / 'out/focal-backend/xt20-lease-retry'
    parent.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix='lease-', dir=parent))
    build = mod_ninja_xpp.build(BUILD)
    manifest = json.loads((build / 'manifest.json').read_text())
    symbols = {name: int(value, 0) for name, value in manifest['symbols'].items()}
    # The runtime's own failure state (lib/focal-host: failure.c and requests.c), file-local.
    failed, step_error = static_words(build / 'mods.elf', 'failed', 'step_error')
    compose_card('xt20-211', build, output / 'sd-card')
    ffboot = (output / 'sd-card/ffboot.bin').read_bytes()
    definition, assets, options = card_definition(resolve_boot('xt20-211'), ffboot,
        storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'})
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

        def until(predicate, label, limit=80):
            for _ in range(limit):
                now = state(label)
                if predicate(now):
                    return now
                camera.run(5_000_000)
                assert board.failure is None, board.failure
            raise AssertionError(f'{label}: {report["steps"][-1]}')

        def change_covered_row():
            before = state('ready')['stock_menu_skips']
            camera.press('DOWN', after=30_000_000)
            until(lambda s: s['stock_menu_skips'] > before, 'covered stock redraw skipped')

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

        def press(key, label, predicate, limit=80):
            camera.press(key, after=30_000_000)
            return until(predicate, label, limit)

        def word(name):
            return struct.unpack('<I', board.read_physical(symbols[name], 4))[0]

        def refuse_open(label):
            """The next lease is refused: the open fails and stock keeps its menu."""
            board.write_physical(symbols['FM_FocalHostXpp_faultNextLeases'], (1).to_bytes(4, 'little'))
            camera.press('EXE_M', after=40_000_000)
            until(lambda s: camera.word(failed) and s['stock_menu'] == 1, label, 200)
            camera.run(300_000_000)
            now = state('after ' + label)
            failure = struct.unpack('<i', board.read_physical(symbols['FM_FocalDisplayStatus'] + 20, 4))[0]
            print('REFUSED', failure, now['probe']['active'], now['stock_menu'])
            assert abs(failure) == 104 and now['probe']['active'] == 0, (failure, now)
            assert now['probe']['error'] == 0, now
            assert now['stock_menu'] == 1 and now['ui_mode'] == 3, now
            assert word('FM_FocalHostXpp_leasesHeld') == 0 and word('FM_FocalHost__toolkit') == 0
            assert word('FM_FocalHostXpp_faultNextLeases') == 0

        def leave_stock_menu():
            camera.press('DISP_B', after=40_000_000)
            until(lambda s: s['stock_menu'] == 0 and s['ui_mode'] == 3, 'stock menu closed', 200)
            camera.run(300_000_000)

        try:
            camera.run(350_000_000)
            assert board.read_physical(mode_address, 1) == b'\x03'
            assert word('FM_FocalHostXpp_leasesHeld') == 0 and word('FM_FocalHost__toolkit') == 0
            top_rec = heap('rec')

            refuse_open('refused open')
            assert word('FM_FocalHostXpp_leaseFailures') == 1
            top_failed = heap('after refusal')
            assert top_failed - top_rec <= 0x4000, (hex(top_rec), hex(top_failed))

            # Leave stock's menu with BACK, then MENU again: the page opens.
            leave_stock_menu()
            camera.press('EXE_M', after=40_000_000)
            now = until(lambda s: s['probe']['active'] == 1 and s['stock_menu'] == 1, 'retried open', 200)
            camera.run(300_000_000)
            print('RETRIED', now['probe']['error'], now['probe']['active'], now['probe']['opens'])
            assert now['probe']['error'] == 0, now
            assert word('FM_FocalHostXpp_leasesHeld') == 1 and word('FM_FocalHost__toolkit') != 0
            assert word('FM_FocalHostXpp_leaseFailures') == 1 and word('FM_FocalHostXpp_leaseRefusals') == 0
            heap('retried')

            # BACK closes both and returns the lease and the heap.
            camera.press('DISP_B', after=40_000_000)
            now = until(lambda s: s['probe']['active'] == 0 and s['stock_menu'] == 0, 'closed', 200)
            camera.run(300_000_000)
            assert word('FM_FocalHostXpp_leasesHeld') == 0 and word('FM_FocalHost__toolkit') == 0
            assert word('FM_FocalHostXpp_leaseRefusals') == 0
            top_closed = heap('closed')
            assert top_closed - top_rec <= 0x4000, (hex(top_rec), hex(top_closed))

            # Another provider (playback) clears the runtime's failure itself: no
            # flag of the page's own may keep it from opening.
            refuse_open('refused again')
            leave_stock_menu()
            for address in (step_error, failed):    # FM_FocalHost_clearFailure()
                board.write_physical(address, bytes(4))
            camera.press('EXE_M', after=40_000_000)
            until(lambda s: s['probe']['active'] == 1 and s['stock_menu'] == 1, 'open after a clear elsewhere', 200)
            camera.run(300_000_000)
            camera.press('DISP_B', after=40_000_000)
            until(lambda s: s['probe']['active'] == 0 and s['stock_menu'] == 0, 'closed again', 200)
            camera.run(300_000_000)

            # PLAY departures. Stock must never run PLAY with Focal's atlas lease
            # still taken from its graphics pool: the lease count is zero at the
            # first observation of PLAY (not only after the return to REC), and
            # no release was ever refused. Each leaves and returns to REC.
            def first_play(label):
                now = until(lambda s: s['ui_mode'] == 4, label, 200)
                held, refused = word('FM_FocalHostXpp_leasesHeld'), word('FM_FocalHostXpp_leaseRefusals')
                print('FIRST PLAY', label, 'leases', held, 'refusals', refused,
                      'toolkit', hex(word('FM_FocalHost__toolkit')))
                assert held == 0 and refused == 0, (label, now)
                camera.run(300_000_000)
                now = state(label + ' in PLAY')
                assert word('FM_FocalHost__toolkit') == 0, (label, now)
                assert word('FM_FocalHostXpp_leasesHeld') == 0 and word('FM_FocalHostXpp_leaseRefusals') == 0, (label, now)
                assert now['probe']['active'] == 0, (label, now)
                camera.press('K_PLAY', after=100_000_000)
                until(lambda s: s['ui_mode'] == 3, label + ' back to REC', 200)
                camera.run(400_000_000)
                assert word('FM_FocalHostXpp_leasesHeld') == 0 and word('FM_FocalHostXpp_leaseRefusals') == 0, label
                assert word('FM_FocalHost__toolkit') == 0, label

            def reopen_and_close(label):
                # The page still opens and closes normally after the departure.
                camera.press('EXE_M', after=40_000_000)
                now = until(lambda s: s['probe']['active'] == 1 and s['stock_menu'] == 1, label + ' open', 200)
                assert now['probe']['error'] == 0, now
                assert word('FM_FocalHostXpp_leasesHeld') == 1
                camera.press('DISP_B', after=40_000_000)
                until(lambda s: s['probe']['active'] == 0 and s['stock_menu'] == 0, label + ' closed', 200)
                camera.run(300_000_000)
                assert word('FM_FocalHostXpp_leasesHeld') == 0 and word('FM_FocalHost__toolkit') == 0

            # 1. Menu open, the page showing.
            camera.press('EXE_M', after=40_000_000)
            until(lambda s: s['probe']['active'] == 1 and s['stock_menu'] == 1, 'reopen for PLAY', 200)
            camera.run(300_000_000)
            assert word('FM_FocalHostXpp_leasesHeld') == 1
            camera.press('K_PLAY', after=60_000_000)
            first_play('menu open')
            reopen_and_close('after menu open')

            # 2. Menu closed: nothing is leased.
            assert word('FM_FocalHostXpp_leasesHeld') == 0
            camera.press('K_PLAY', after=60_000_000)
            first_play('menu closed')

            # 3. Q menu (after a page that was closed).
            camera.press('K_Q', after=100_000_000)
            until(lambda s: s['probe']['active'] == 1 and s['stock_menu'] == 1, 'Q opens', 200)
            node = int(target['symbols']['menu_node'], 0)
            table = camera.word(node)
            assert camera.word(table + 24) == 2, 'stock Q menu under Focal'
            assert word('FM_FocalHostXpp_leasesHeld') == 1
            camera.press('K_PLAY', after=60_000_000)
            first_play('Q menu')
            camera.press('K_Q', after=100_000_000)
            camera.run(200_000_000)
            camera.press('DISP_B', after=60_000_000)
            camera.run(300_000_000)

            # 4. PLAY right after MENU, before and while the page opens. Stock
            # ignores a PLAY press that arrives while its menu is still opening;
            # that case is not a departure, and the page then closes normally.
            departures = 0
            for delay in (0, 15_000_000, 40_000_000, 80_000_000, 150_000_000, 250_000_000):
                label = f'quick PLAY after MENU +{delay // 1_000_000}M'
                camera.press('EXE_M', hold=5_000_000, after=delay)
                camera.press('K_PLAY', hold=5_000_000, after=0)
                for _ in range(100):
                    now = state(label)
                    if now['ui_mode'] == 4:
                        break
                    camera.run(5_000_000)
                    assert board.failure is None, board.failure
                if now['ui_mode'] == 4:   # the first observation of PLAY
                    assert word('FM_FocalHostXpp_leasesHeld') == 0 and word('FM_FocalHostXpp_leaseRefusals') == 0, (label, now)
                camera.run(300_000_000)
                if state(label)['ui_mode'] == 3:
                    print('QUICK PLAY ignored by stock', label)
                    camera.press('DISP_B', after=40_000_000)
                    until(lambda s: s['probe']['active'] == 0 and s['stock_menu'] == 0, label + ' closed', 200)
                    camera.run(300_000_000)
                    assert word('FM_FocalHostXpp_leasesHeld') == 0 and word('FM_FocalHost__toolkit') == 0, label
                    continue
                departures += 1
                print('QUICK PLAY', label, 'mode', state(label)['ui_mode'], 'leases', word('FM_FocalHostXpp_leasesHeld'),
                      'refusals', word('FM_FocalHostXpp_leaseRefusals'))
                assert word('FM_FocalHostXpp_leasesHeld') == 0 and word('FM_FocalHostXpp_leaseRefusals') == 0, label
                camera.run(300_000_000)
                assert word('FM_FocalHost__toolkit') == 0, label
                camera.press('K_PLAY', after=100_000_000)
                until(lambda s: s['ui_mode'] == 3, label + ' back to REC', 200)
                camera.run(400_000_000)
                assert word('FM_FocalHostXpp_leasesHeld') == 0 and word('FM_FocalHostXpp_leaseRefusals') == 0, label
                reopen_and_close(f'after quick PLAY +{delay // 1_000_000}M')
            print('QUICK PLAY departures', departures)
            assert departures >= 2
        finally:
            (output / 'receipt.json').write_text(json.dumps(report, indent=2) + '\n')
