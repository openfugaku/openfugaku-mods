"""The X-T20 REC menu in FocalUI's layout: the X-T20's own tabs and rows.

Owner decision 2026-11-12: the X-T20 keeps its stock menu organisation (tabs,
their icons, rows and order); only the look follows FocalUI on the X70. The
test opens the page, steps through every tab with the front dial, focuses the
rail and the rows, scrolls a long tab and keeps a screenshot of each screen.
Emulator evidence only."""
import importlib.util
import json
import os
from pathlib import Path
import struct
import tempfile

from PIL import Image
import pytest

from decomp.mods.lib.tests import modtest
from tools import firmware_registry as registry
from tools.focalized_ui.observation import read_observation
from tools import stock_facts

MOD = registry.ROOT / 'decomp/mods/focalized-ui'
pytestmark = [pytest.mark.slow,
              pytest.mark.focalized_ui_cpu_seconds(75), pytest.mark.timeout(1200)]
STATE = 'tab row top rail rows page pages'.split()
WIDTH, HEIGHT = 720, 480
GLYPH_PROBE_FIELDS = (
    'builds', 'missing_glyph_draws', 'resident_glyphs', 'evictions', 'atlas_full',
    'held_builds', 'submitted_incomplete', 'last_job_ms',
)
# Stock row counts of IMAGE QUALITY, AF/MF, SHOOTING, FLASH, MOVIE and SET UP.
STOCK_ROWS = [18, 16, 10, 6, 7, 7]
STOCK_IMAGE_QUALITY_ROWS = [
    'IMAGE SIZE', 'IMAGE QUALITY', 'RAW RECORDING', 'FILM SIMULATION', 'GRAIN EFFECT',
    'DYNAMIC RANGE', 'WHITE BALANCE', 'HIGHLIGHT TONE', 'SHADOW TONE', 'COLOR',
    'SHARPNESS', 'NOISE REDUCTION', 'LONG EXPOSURE NR', 'LENS MODULATION OPTIMIZER',
    'COLOR SPACE', 'PIXEL MAPPING', 'SELECT CUSTOM SETTING', 'EDIT/SAVE CUSTOM SETTING',
]
# The modeled LCD shows the UI about 300M instructions later.
LCD_LAG = 320_000_000


@pytest.mark.parametrize('scenario', [
    'stock-tabs', 'rail-af-paging', 'shared-mod-rows', 'grouped-order', 'grouped-reopen',
    'complete-glyph-frames', 'complete-glyph-frames-evf',
])
def test_xt20_menu_keeps_stock_tabs_in_focal_layout(scenario):
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition
    from tools.sd_boot.xpp_mods import compose_card, load_target

    root = registry.ROOT
    parent = root / 'out/focal-backend/xt20-menu-tabs'
    parent.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix=f'tabs-{scenario}-', dir=parent))
    check_glyph_frames = scenario.startswith('complete-glyph-frames')
    build = modtest.shared('xt20-211-tests')
    manifest = json.loads((build / 'manifest.json').read_text())
    symbols = {name: int(value, 0) for name, value in manifest['symbols'].items()}
    menu_manifest = json.loads((build / manifest['menu_manifest']['file']).read_text())
    expected_rows = STOCK_ROWS.copy()
    expected_rows[1] += 1  # FOCUS PEAKING in AF/MF SETTING.
    setup_node = symbols.get('ui_setup_menu_node')
    expected_rows[5] += sum(
        item.get('parent') == setup_node and 'menu' in item.get('surfaces', [])
        for item in menu_manifest['items'] if setup_node is not None
    )
    compose_card('xt20-211', build, output / 'sd-card')
    ffboot = (output / 'sd-card/ffboot.bin').read_bytes()
    grouped = scenario in ('grouped-order', 'grouped-reopen')
    evf = scenario.endswith('-evf')
    # GROUPED MENU is on by default: only a card that says OFF has stock's tabs.
    card_files = (None if grouped else
                  {'FUJIMOD/SETTINGS.JSN': b'{"ui":{"grouped_shooting_menu":false}}'})
    definition, assets, options = card_definition(resolve_boot('xt20-211'), ffboot,
        storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'},
        card_files=card_files)
    target_symbols = load_target('xt20-211')['symbols']
    mode_address = int(target_symbols['ui_mode'], 0)
    menu_open_address = int(target_symbols['menu_open'], 0)
    firmware_entry = registry.load('xt20-211')
    report = dict(firmware_sha256=manifest['firmware_sha256'], scenario=scenario, screens=[])

    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        from emulator.viewer.camera_catalog import CameraCatalog
        from emulator.viewer.xpp.walkthrough import gpio_lines
        _, FOCUS = gpio_lines(CameraCatalog.load('xt20-211').data['inputs'])
        for bank, bit, high in FOCUS['mf']:
            board.native.xpp_gpio_input('gpio', bank, bit, high)

        def words(address, count):
            return struct.unpack(f'<{count}I', board.read_physical(address, 4 * count))

        def state():
            return dict(zip(STATE, words(symbols['FM_XppFocal_menuState'], len(STATE))))

        def error():
            return words(symbols['FM_XppFocal_probe'], 5)[4]

        def menu_model():
            tabs, max_rows = 7, 32  # Includes the optional MY MENU probe slot.
            word_count = 3 + 2 * tabs
            raw = board.read_physical(
                symbols['FM_XppFocal_menuModelProbe'],
                4 * word_count + 48 * tabs + 2 * 40 * max_rows)
            values = struct.unpack(f'<{word_count}I', raw[:4 * word_count])
            text = raw[4 * word_count:]
            rows = list(values[3:3 + values[2]])
            labels = text[48 * tabs:48 * tabs + 40 * max_rows]
            first_tab_labels = [
                labels[index * 40:(index + 1) * 40].split(b'\0')[0].decode()
                for index in range(rows[0])]
            return dict(ready=values[0], error=values[1], tabs=values[2],
                        rows=rows, labels=first_tab_labels)

        helper_path = root / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py'
        spec = importlib.util.spec_from_file_location('tabs_xt20_camera', helper_path)
        helper = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(helper)
        facts = json.loads(stock_facts.firmware_file(firmware_entry, 'facts.json').read_text())['facts']
        camera = helper.Camera(board, facts, options['xpp_adc']['samples'])

        if check_glyph_frames:
            probe = symbols['FM_FocalRenderer_glyphFrameProbe']
            review = os.environ.get('FOCAL_GLYPH_REVIEW')
            capture = review and Path(review) / ('evf' if evf else 'lcd')
            stage = None
            probe_samples = []
            last_probe = None
            last_pixels = {}
            report['scanouts'] = []
            report['stage_ticks'] = {}
            report['ticks_per_second'] = options['xpp_sub_cpu']['clock']['ticks_per_second']
            report['glyph_probe_fields'] = GLYPH_PROBE_FIELDS
            report['glyph_frames'] = probe_samples
            if capture:
                capture.mkdir(parents=True, exist_ok=True)

            def start_stage(label):
                nonlocal stage
                stage = label
                report['stage_ticks'][label] = board.virtual_ticks

            def capture_run(instructions):
                nonlocal last_probe
                for _ in range(instructions // 1_000_000):
                    board.run(1_000_000)
                    assert board.failure is None, board.failure
                    current = words(probe, len(GLYPH_PROBE_FIELDS))
                    if stage and current != last_probe:
                        probe_samples.append([stage, *current])
                    last_probe = current
                    for panel, sequence, width, height, rgba in board.native.take_frames():
                        if stage:
                            report['scanouts'].append([stage, panel, sequence, width, height, board.virtual_ticks])
                        pixels = bytes(rgba)
                        if capture and stage and pixels != last_pixels.get(panel):
                            Image.frombytes('RGBA', (width, height), pixels).save(
                                capture / f'{stage}-{panel}-{sequence:05d}.png')
                        last_pixels[panel] = pixels

            camera.run = capture_run

        from emulator.viewer.xpp.inputs import XppAdcInputs
        from tools.bringup.reference_inputs import _catalog_controls
        selected = _catalog_controls(firmware_entry, root=root)
        inputs = XppAdcInputs(board, selected['physical_controls'], selected['control_ids'],
            facts['cfgdata_location'], options['xpp_adc']['samples'],
            firmware_id='xt20-211', body_id=selected['body']['id'],
            connections=selected['body']['connections'])

        def until(predicate, label, limit=60):
            for _ in range(limit):
                if predicate():
                    return state()
                camera.run(5_000_000)
                assert board.failure is None, board.failure
            raise AssertionError(f'{label}: {state()}')

        def shot(name):
            camera.run(LCD_LAG)
            assert error() == 0, error()
            Image.frombytes('RGBA', (WIDTH, HEIGHT), camera.frame[3]).save(output / f'{name}.png')
            report['screens'].append(dict(name=name, **state()))

        try:
            camera.run(350_000_000)
            assert board.read_physical(mode_address, 1) == b'\x03'
            model = menu_model()
            assert model['ready'] == 1 and model['error'] == 0 and model['tabs'] == 6, model
            assert model['rows'] == expected_rows, model
            assert model['labels'] == STOCK_IMAGE_QUALITY_ROWS, model
            if grouped:
                ui_settings_io = symbols['FM_XppFocal_uiSettings'] + 32
                report['ui_settings_state'] = words(ui_settings_io, 11)[10]
            if check_glyph_frames:
                if evf:
                    camera.press('VIEW')
                    assert any(len(pixels) == 1024 * 768 * 4
                               for pixels in last_pixels.values())
                start_stage('01-open')
            camera.press('EXE_M', after=40_000_000)
            now = until(lambda: words(symbols['FM_XppFocal_probe'], 4)[3] == 1, 'open')
            assert now['tab'] == 0 and now['row'] == 0, now
            if grouped:
                assert now['rows'] == sum(expected_rows[:5]) and now['pages'] == 5, now
            else:
                assert now['rows'] == expected_rows[0] and now['pages'] == 3, now
            until(lambda: words(symbols['xpp_gl_ack_count_record'], 1)[0] > 0,
                  'first Focal frame acknowledged', limit=120)
            # The tabs were read on the page's own 6 KiB stack (filled with 0x5a).
            stack = board.read_physical(symbols['FM_XppFocal_prepareStack'], 6144)
            untouched = len(stack) - len(stack.lstrip(b'\x5a'))
            report['prepare_stack_used'] = len(stack) - untouched
            assert 0 < report['prepare_stack_used'] < len(stack) * 3 // 4, report
            if scenario in ('stock-tabs', 'grouped-order'):
                shot('tab-0')
            if grouped:
                seen = read_observation(board, symbols, complete=False)
                assert seen is not None and seen.list
                assert seen.title.utf8 == b'SHOOTING MENU'
                assert seen.row_count > now['rows'], (seen.row_count, now)

            if scenario == 'grouped-order':
                last = sum(expected_rows[:5]) - 1
                # The front dial steps tabs from a row. Each tab opens on its own
                # section: the row above it still belongs to the tab before.
                report['tab_starts'] = []
                for tab in (1, 2, 3, 4):
                    inputs.turn_dial('front_command_dial', 1)
                    now = until(lambda: state()['tab'] == tab, f'dial to tab {tab}')
                    first = now['row']
                    seen = read_observation(board, symbols, complete=False)
                    report['tab_starts'].append([tab, first, seen.focused_label.utf8.decode()])
                    shot(f'grouped-tab-{tab}')
                    camera.press('UP', after=30_000_000)
                    now = until(lambda: state()['row'] == first - 1, f'the row above tab {tab}')
                    seen = read_observation(board, symbols, complete=False)
                    report['tab_starts'].append([now['tab'], now['row'], seen.focused_label.utf8.decode()])
                    assert now['tab'] == tab - 1, now
                    camera.press('DOWN', after=30_000_000)
                    until(lambda: state()['row'] == first and state()['tab'] == tab, f'tab {tab} again')
                for tab in (3, 2, 1, 0):
                    inputs.turn_dial('front_command_dial', -1)
                    until(lambda: state()['tab'] == tab, f'dial back to tab {tab}')
                until(lambda: state()['row'] == 0, 'the first row')
                camera.press('UP', after=30_000_000)
                now = until(lambda: state()['row'] == last, 'wrap to the final grouped row')
                assert now['tab'] == 4 and now['page'] == 4 and now['top'] < now['row'], now
                shot('grouped-bottom')
                seen = read_observation(board, symbols, complete=False)
                assert seen is not None
                assert seen.first_visible <= seen.focused_index < seen.first_visible + seen.visible_count
                inputs.turn_dial('front_command_dial', 1)
                now = until(lambda: state()['tab'] == 5, 'SET UP after the last shooting tab')
                assert now['rows'] == expected_rows[5] and now['row'] == 0, now
                inputs.turn_dial('front_command_dial', 1)
                now = until(lambda: state()['tab'] == 6, 'MY MENU after SET UP')
                assert now['rows'] == 1 and now['row'] == 0, now
                inputs.turn_dial('front_command_dial', 1)
                until(lambda: state()['tab'] == 0 and state()['row'] == 0, 'first shooting tab')
            elif scenario == 'grouped-reopen':
                camera.press('LEFT', after=30_000_000)
                until(lambda: state()['rail'] == 1, 'focus grouped rail before closing')
                camera.press('DISP_B', after=30_000_000)
                until(lambda: words(symbols['FM_XppFocal_probe'], 4)[3] == 0
                      and board.read_physical(menu_open_address, 1) == b'\x00',
                      'close grouped menu')
                camera.run(LCD_LAG)
                camera.press('EXE_M', after=40_000_000)
                now = until(lambda: words(symbols['FM_XppFocal_probe'], 4)[3] == 1, 'reopen grouped menu')
                assert now['rows'] == sum(expected_rows[:5]) and now['tab'] == 0 and now['row'] == 0, now

            elif scenario == 'stock-tabs':
                # The shared tree uses the focused rail for tab navigation.
                camera.press('LEFT', after=30_000_000)
                until(lambda: state()['rail'] == 1, 'focus the tab rail')
                for tab in (1, 2, 3, 4, 5, 6, 0):
                    camera.press('DOWN', after=30_000_000)
                    now = until(lambda tab=tab: state()['tab'] == tab and state()['rail'] == 1,
                                f'rail tab {tab}')
                    # SHOOTING begins on its first selectable row.
                    rows = 1 if tab == 6 else expected_rows[tab]
                    assert now['rows'] == rows and now['row'] == int(tab == 2), now

            elif check_glyph_frames:
                camera.run(LCD_LAG)
                start_stage('00-position')
                camera.press('LEFT', after=30_000_000)
                until(lambda: state()['rail'] == 1, 'rail')
                for tab in (1, 2):
                    camera.press('DOWN', after=30_000_000)
                    until(lambda tab=tab: state()['tab'] == tab, f'rail tab {tab}')
                camera.run(LCD_LAG)
                before = dict(zip(GLYPH_PROBE_FIELDS, words(probe, len(GLYPH_PROBE_FIELDS))))
                for label, tab in (('02-shooting-to-af', 1), ('03-af-to-iq', 0)):
                    start_stage(label)
                    camera.press('UP', after=30_000_000)
                    until(lambda tab=tab: state()['tab'] == tab and state()['rail'] == 1,
                          f'rail tab {tab}')
                    camera.run(LCD_LAG)
                after = dict(zip(GLYPH_PROBE_FIELDS, words(probe, len(GLYPH_PROBE_FIELDS))))
                assert after['builds'] > before['builds'], (before, after)
                assert after['submitted_incomplete'] == before['submitted_incomplete'] == 0, probe_samples
                if evf:
                    camera.run(LCD_LAG)  # Let the previous EVF bands reach scanout.
                start_stage('04-setup')
                camera.press('UP', after=30_000_000)
                until(lambda: state()['tab'] == 6, 'empty MY MENU')
                camera.press('UP', after=30_000_000)
                until(lambda: state()['tab'] == 5, 'SET UP')
                camera.press('RIGHT', after=30_000_000)
                camera.run(LCD_LAG)
                start_stage('05-play')
                camera.press('K_PLAY', after=60_000_000)
                camera.run(LCD_LAG)
                assert board.read_physical(mode_address, 1) == b'\x04'
                assert error() == 0
                final = dict(zip(GLYPH_PROBE_FIELDS, words(probe, len(GLYPH_PROBE_FIELDS))))
                assert final['submitted_incomplete'] == 0, probe_samples

            elif scenario == 'rail-af-paging':
                # LEFT focuses the rail; DOWN changes tab; RIGHT returns to the rows.
                camera.press('LEFT', after=30_000_000)
                until(lambda: state()['rail'] == 1, 'rail')
                camera.press('DOWN', after=30_000_000)
                until(lambda: state()['tab'] == 1 and state()['rail'] == 1, 'rail down')
                camera.press('RIGHT', after=30_000_000)
                until(lambda: state()['rail'] == 0, 'rows')
                camera.press('UP', after=30_000_000)
                until(lambda: state()['rail'] == 0 and state()['row'] == expected_rows[1] - 1,
                      'wrap up')
                now = state()
                assert now['top'] == expected_rows[1] - 7
                assert now['page'] == now['row'] // 8, now
                shot('af-last-row')

            elif scenario == 'shared-mod-rows':
                from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import Menu

                camera.symbols = {
                    **{name: int(value, 0) for name, value in target_symbols.items()},
                    **symbols,
                }
                menu = Menu(camera, camera.symbols)
                menu.goto_tab(1)
                menu.select(9)
                seen = read_observation(board, symbols, complete=False)
                assert seen.focused_label.utf8 == b'MF ASSIST'
                menu.select(10)
                seen = read_observation(board, symbols, complete=False)
                assert seen.focused_label.utf8 == b'FOCUS PEAKING'
                menu.press('EXE_M')
                menu.until(lambda: read_observation(board, symbols, complete=False).depth == 2)
                for position, caption in enumerate((b'PEAKING STYLE', b'COLORS', b'B&W VIEW')):
                    seen = read_observation(board, symbols, complete=False)
                    assert seen.row_count == 3 and seen.focused_label.utf8 == caption
                    if position < 2:
                        menu.press('DOWN')
                        menu.until(lambda: read_observation(
                            board, symbols, complete=False).focused_index == position + 1)
                shot('af-focus-peaking')
        finally:
            (output / 'receipt.json').write_text(json.dumps(report, indent=2) + '\n')
