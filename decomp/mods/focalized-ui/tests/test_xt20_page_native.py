"""X-T20 2.11 emulator coverage for Focalized UI's first page."""
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import time

import pytest

from decomp.mods.lib.tests import modtest
from tools import firmware_registry as registry
from tools import stock_facts


MOD = registry.ROOT / 'decomp/mods/focalized-ui'
WIDTH, HEIGHT = 720, 480
# Host frames project the native straight ABGR scanout into B,G,R,A bytes.
TITLE_COLOR = bytes((32, 30, 30, 255))
STOCK_OSD_ANCHORS = ((690, 80), (110, 450))
# Stock row counts of IMAGE QUALITY, AF/MF, SHOOTING, FLASH, MOVIE and SET-UP.
STOCK_ROWS = [18, 16, 10, 6, 7, 7]
STOCK_IMAGE_QUALITY_ROWS = [
    'IMAGE SIZE', 'IMAGE QUALITY', 'RAW RECORDING', 'FILM SIMULATION', 'GRAIN EFFECT',
    'DYNAMIC RANGE', 'WHITE BALANCE', 'HIGHLIGHT TONE', 'SHADOW TONE', 'COLOR',
    'SHARPNESS', 'NOISE REDUCTION', 'LONG EXPOSURE NR', 'LENS MODULATION OPTIMIZER',
    'COLOR SPACE', 'PIXEL MAPPING', 'SELECT CUSTOM SETTING', 'EDIT/SAVE CUSTOM SETTING',
]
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
RUNTIME_FIELDS = 'laid_out requested presented last_input'.split()
STATS_FIELDS = (
    'width height buffers frames flips fps shown_fps total_ms bind_t submit_t draw_t '
    'restore_t last_draw_ms last_flip_wait_ms error gl_error egl_error depth_bits stencil_bits '
    'render_width render_height'
).split()


def _pixel(frame, x, y):
    _, width, height, rgba = frame
    assert (width, height) == (WIDTH, HEIGHT)
    offset = (y * width + x) * 4
    return rgba[offset:offset + 4]


def _menu_visible(frame):
    # The FocalUI title band (X100VI theme title_background), drawn on every page.
    return _pixel(frame, 400, 4) == TITLE_COLOR


def _stock_anchors(frame):
    return [list(_pixel(frame, x, y)) for x, y in STOCK_OSD_ANCHORS]


def _menu_model(board, address):
    tabs, rows = 7, 32  # Includes the optional MY MENU probe slot.
    size = 4 * (3 + 2 * tabs) + 48 * tabs + 2 * 40 * rows
    raw = board.read_physical(address, size + 4 * rows)
    words = struct.unpack(f'<{3 + 2 * tabs}I', raw[:4 * (3 + 2 * tabs)])
    text = raw[4 * (3 + 2 * tabs):]

    def strings(data, size, count):
        return [data[i * size:(i + 1) * size].split(b'\0')[0].decode('utf-8', 'replace')
                for i in range(count)]
    titles = strings(text, 48, tabs)
    text = text[48 * tabs:]
    count = words[3]
    fixed_tabs = words[2]
    vectors = struct.unpack_from(f'<{rows}I', raw, size)
    return dict(ready=words[0], error=words[1], tabs=fixed_tabs,
                rows=list(words[3:3 + fixed_tabs]),
                valued=list(words[3 + tabs:3 + tabs + fixed_tabs]),
                titles=titles[:fixed_tabs], labels=strings(text, 40, rows)[:count],
                values=strings(text[40 * rows:], 40, rows)[:count],
                value_vectors=list(vectors)[:count])


def _firmware_hashes(firmware_dir):
    manifest = json.loads((firmware_dir / 'manifest.json').read_text())
    declared = {Path(row['file']).name: row for row in manifest['sections']
                if row.get('file', '').endswith('.bin')}
    local = {path.name: path for path in firmware_dir.glob('*.bin')}
    assert set(local) == set(declared), (sorted(set(declared) - set(local)),
                                          sorted(set(local) - set(declared)))
    hashes = {}
    for name, path in sorted(local.items()):
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        assert digest == declared[name]['sha256'], (name, digest, declared[name]['sha256'])
        hashes[name] = digest
    return manifest, hashes


@pytest.mark.focalized_ui_cpu_seconds(75)
@pytest.mark.timeout(600)
def test_xt20_focal_page_native():
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition
    from tools.sd_boot.xpp_mods import compose_card, load_target

    root = registry.ROOT
    worker_output = root / 'out/focal-backend/xt20-page-native'
    worker_output.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix='focal-page-native-', dir=worker_output))
    task_started = time.perf_counter()
    mod = root / 'decomp/mods/focalized-ui'
    build = modtest.shared('xt20-211-tests')
    report = dict(
        scope='Focalized UI X-T20 2.11 milestone 1, emulator only',
        display=dict(width=WIDTH, height=HEIGHT, title_rgba=list(TITLE_COLOR)),
        firmware_hashes={},
        input_observations=[],
        unchecked_inputs=[dict(control='front dial push', code=35,
                               reason='the generated input catalog has no scanner witness')],
        evidence_limits=[
            'LCD pixels and output acknowledgment are emulator observations only',
            'camera behavior, panel timing, EVF output and touch navigation are unchecked',
            'stock menu table-pointer stability is observed only in this emulator run',
        ],
        build='xt20-211-tests',
        timings={},
        history=[],
    )
    receipt = output / 'receipt.json'
    receipt.write_text(json.dumps(report, indent=2) + '\n')

    firmware_entry = registry.load('xt20-211')
    firmware_manifest, firmware_hashes = _firmware_hashes(
        registry.path(firmware_entry, 'mapped'))
    report['firmware_hashes'] = dict(source_sha256=firmware_manifest['source_sha256'],
                                     sections=firmware_hashes)
    receipt.write_text(json.dumps(report, indent=2) + '\n')

    build_started = time.perf_counter()
    report['timings']['build_seconds'] = round(time.perf_counter() - build_started, 3)
    manifest = json.loads((build / 'manifest.json').read_text())
    assert manifest['firmware_sha256'] == firmware_manifest['source_sha256']
    symbols = {name: int(value, 0) for name, value in manifest['symbols'].items()}
    menu_manifest = json.loads((build / manifest['menu_manifest']['file']).read_text())
    expected_rows = STOCK_ROWS.copy()
    expected_rows[1] += 1  # FOCUS PEAKING in AF/MF SETTING.
    setup_node = symbols['ui_setup_menu_node']
    expected_rows[5] += sum(
        item.get('parent') == setup_node and 'menu' in item.get('surfaces', [])
        for item in menu_manifest['items']
    )
    units = {unit['name'] for unit in manifest['mods']}
    required_units = {
        'lib-focal-host/xpp', 'lib-focal/gl-renderer', 'lib-xpp-gl',
        'lib-xpp-gl-session', 'lib-gpu/xpp',
        'lib-xpp-osd-publish', 'lib-glyphs-xpp', 'lib-memory/xpp/native-heap',
        'lib-focal/components', 'lib-xpp-settings',
        'lib-spare-memory', 'lib-spare-memory/xpp',
    }
    assert required_units <= units, (required_units - units, sorted(units))
    assert not units.intersection({'lib-gl', 'lib-compositor',
                                   'lib-stock-resources/exr2/glyphs', 'lib-touch'}), sorted(units)
    assert 'focalized-ui/session' not in units, units
    xpp_sources = json.loads((mod / 'mod.json').read_text())['xpp']['sources']
    assert set(xpp_sources) == {
        'artwork_xt20_211.c', 'xpp/input_profile.c', 'xt20_image_quality.c',
        'xpp/stock_text.c',
        'xpp/confirmation.c', 'xpp/scene_cover.c', 'xt20_scene.c',
        'xpp/tap_navigation.c', 'xpp/root.c', 'xpp/root_menu_page.c', 'xt20_main.c',
        'touch_params_xt20_211.c', 'xpp/menu_model.c', 'xpp/menu_state.c',
        'xpp/menu_arrangement.c', 'xpp/editors.c', 'xt20_calendar.c',
        'fn_setting.c', 'xpp/fn_setting.c', 'assignment_tabs.c', 'xpp/assignment_places.c',
        'xt20_tone_curve.c', 'xt20_film_editor.c', 'xt20_film_editor_page.c', 'xpp/q_screen.c', 'xt20_flight.c',
        'xpp/banner.c', 'xpp/text_fields.c', 'xpp/live_slider.c',
        'q_menu_view.c', 'q_assignment_view.c', 'q_value.c'}
    compose_card('xt20-211', build, output / 'sd-card')
    ffboot = (output / 'sd-card/ffboot.bin').read_bytes()
    definition, assets, options = card_definition(resolve_boot('xt20-211'), ffboot,
        storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'})
    target = load_target('xt20-211')
    mode_address = int(target['symbols']['ui_mode'], 0)
    menu_open_address = int(target['symbols']['menu_open'], 0)
    menu_node_address = int(target['symbols']['menu_node'], 0)
    persistent_ranges = sorted(
        (int(row['address'], 0), int(row['address'], 0) + int(row['size'], 0))
        for row in target['audit']['persistent'].values())
    merged_persistent_ranges = []
    for low, high in persistent_ranges:
        if merged_persistent_ranges and low <= merged_persistent_ranges[-1][1]:
            merged_persistent_ranges[-1] = (merged_persistent_ranges[-1][0],
                                            max(merged_persistent_ranges[-1][1], high))
        else:
            merged_persistent_ranges.append((low, high))

    probe_address = symbols['FM_XppFocal_probe']
    code_region = next(region for region in manifest['regions']
                       if int(region['address'], 0) <= probe_address <
                       int(region['address'], 0) + int(region['size']))
    code_low = int(code_region['address'], 0)
    code_high = code_low + int(code_region['size'])
    quality_probe_address = symbols['Focalized_xt20QualityProbe']
    runtime_address = symbols['FM_FocalHostStatus']
    gl_state_address = symbols['xpp_gl_state_record']
    gl_stats_address = symbols['xpp_gl_stats_record']
    ack_count_address = symbols['xpp_gl_ack_count_record']
    ack_sequence_address = symbols['xpp_gl_ack_sequence_record']
    ack_timeout_address = symbols['xpp_gl_ack_timeout_record']
    windows_address = symbols['xpp_gl_window_frames_record']
    copied_address = symbols['xpp_osd_publish_copied_record']
    active_address = symbols['xpp_osd_publish_active_record']
    published_address = symbols['xpp_osd_publish_published_record']
    language_address = int(target['symbols']['ui_language_setting'], 0)
    report['test_inputs'] = dict(probe=hex(probe_address), runtime=hex(runtime_address),
        gl_state=hex(gl_state_address), gl_stats=hex(gl_stats_address),
        persistent_ranges=[[hex(low), hex(high)] for low, high in merged_persistent_ranges])

    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        latest_lcd = None
        lcd_counts = {}
        lcd_sizes = {}
        baseline_stock_pixel = None
        stock_menu_node_before = None

        def words(address, count):
            return struct.unpack(f'<{count}I', board.read_physical(address, count * 4))

        def probe():
            return dict(zip(PROBE_FIELDS, words(probe_address, len(PROBE_FIELDS)), strict=True))

        def runtime():
            return dict(zip(RUNTIME_FIELDS, words(runtime_address, len(RUNTIME_FIELDS)), strict=True))

        def gl_stats():
            return dict(zip(STATS_FIELDS, words(gl_stats_address, len(STATS_FIELDS)), strict=True))

        def collect_lcd():
            nonlocal latest_lcd
            for output_id, sequence, width, height, rgba in board.native.take_frames():
                lcd_counts[output_id] = lcd_counts.get(output_id, 0) + 1
                lcd_sizes[output_id] = (width, height)
                if output_id == 0:
                    latest_lcd = (sequence, width, height, bytes(rgba))

        def focal_scanout():
            lcd = dict(json.loads(board.native.device_states('xpp-display-output'))[0]['words'])
            return lcd.get(0x230, 0) if lcd.get(0x320) == 304 else 0

        def snapshot(label):
            state = dict(label=label, instructions=board.instructions,
                ui_mode=board.read_physical(mode_address, 1)[0],
                native_menu_active=board.read_physical(menu_open_address, 1)[0],
                native_menu_table=hex(words(menu_node_address, 1)[0]),
                probe=probe(), quality_probe=words(quality_probe_address, 32),
                runtime=runtime(), gl_state=words(gl_state_address, 1)[0],
                gl_stats=gl_stats(), ack_count=words(ack_count_address, 1)[0],
                ack_sequence=words(ack_sequence_address, 1)[0],
                ack_timeouts=words(ack_timeout_address, 1)[0],
                window_frames=words(windows_address, 1)[0], focal_scanout=focal_scanout(),
                copied=words(copied_address, 1)[0],
                published=words(published_address, 1)[0],
                osd_publish_active=words(active_address, 1)[0],
                language_setting=board.read_physical(language_address, 1)[0])
            if latest_lcd:
                state['lcd'] = dict(sequence=latest_lcd[0], width=latest_lcd[1],
                    height=latest_lcd[2], menu_visible=_menu_visible(latest_lcd),
                    stock_anchors=_stock_anchors(latest_lcd),
                    rgba_sha256=hashlib.sha256(latest_lcd[3]).hexdigest())
            report['history'].append(state)
            report['lcd'] = dict(counts={str(k): v for k, v in lcd_counts.items()},
                                 sizes={str(k): list(v) for k, v in lcd_sizes.items()})
            receipt.write_text(json.dumps(report, indent=2) + '\n')
            return state

        def healthy(state, shown):
            assert state['probe']['registered'] == 1 and state['probe']['error'] == 0, state
            assert state['probe']['active'] == int(shown), state
            assert state['gl_state'] == 2 if shown else state['gl_state'] in (0, 2), state
            assert state['gl_stats']['error'] == 0, state
            if shown:
                assert state['gl_stats']['render_width'] == WIDTH, state
                assert state['gl_stats']['render_height'] == HEIGHT, state
                assert state['ack_count'] > 0, state
                assert state['ack_timeouts'] == 0, state
                assert 0 < state['ack_sequence'] <= state['window_frames'], state
                assert state['focal_scanout'] and state['gl_stats']['buffers'] == 2, state
                assert state['copied'] == state['published'] == 0, state
            else:
                assert state['focal_scanout'] == 0, state
                assert state['osd_publish_active'] == 0, state
            assert board.failure is None, board.failure

        menu_node_address = int(target['symbols']['menu_node'], 0)

        def stock_row():
            return words(menu_node_address + 8, 1)[0]

        def wait_lcd(predicate, label, *, acknowledged=False, limit=120):
            for _ in range(limit):
                if latest_lcd and predicate(latest_lcd) and (
                    not acknowledged or (focal_scanout() and words(ack_count_address, 1)[0] > 0 and
                        0 < words(ack_sequence_address, 1)[0] <= words(windows_address, 1)[0])):
                    return snapshot(label)
                board.run(10_000_000)
                collect_lcd()
                assert board.failure is None, board.failure
            raise AssertionError(f'{label}: expected LCD state did not arrive')

        def record_input(control, expected_code, before, after, *, expected_consumed=None):
            press_seen = (after['last_control_press_serial'] > before['key_events'] and
                          after['last_control_press_key'] == expected_code)
            release_seen = (after['last_control_release_serial'] > before['key_events'] and
                            after['last_control_release_key'] == expected_code)
            observation = dict(control=control, code=expected_code,
                press_phase=(after['last_control_press_phase'] if press_seen else None),
                press_reached_filter=press_seen,
                release_phase=(after['last_control_release_phase'] if release_seen else None),
                release_reached_filter=release_seen,
                reached_filter=press_seen or release_seen,
                last_key=after['last_key'], last_phase=after['last_phase'],
                press_consumed=(after['last_control_press_consumed'] if press_seen else None),
                release_consumed=(after['last_control_release_consumed'] if release_seen else None),
                consumed=(after['last_control_press_consumed'] if press_seen else
                          after['last_control_release_consumed'] if release_seen else None))
            report['input_observations'].append(observation)
            receipt.write_text(json.dumps(report, indent=2) + '\n')
            if expected_consumed is not None:
                if press_seen: assert after['last_control_press_consumed'] == expected_consumed, observation
                if release_seen: assert after['last_control_release_consumed'] == expected_consumed, observation
            return observation

        def wait_control(before, expected_code, label, *, optional=False, wait_release=False, limit=32):
            for _ in range(limit):
                after = probe()
                if wait_release:
                    seen = (after['last_control_release_serial'] > before['key_events'] and
                            after['last_control_release_key'] == expected_code)
                else:
                    seen = (after['last_control_press_serial'] > before['key_events'] and
                            after['last_control_press_key'] == expected_code)
                if seen:
                    return after
                run_camera(10_000_000)
            if optional:
                return probe()
            raise AssertionError(f'{label}: control code {expected_code} did not reach the filter')

        try:
            helper_path = root / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py'
            spec = importlib.util.spec_from_file_location('focalized_ui_xt20_camera', helper_path)
            helper = importlib.util.module_from_spec(spec)
            assert spec.loader is not None
            spec.loader.exec_module(helper)
            facts = json.loads(stock_facts.firmware_file(firmware_entry, 'facts.json').read_text())['facts']
            camera = helper.Camera(board, facts, options['xpp_adc']['samples'])

            def sync_lcd():
                nonlocal latest_lcd
                if camera.frame is None:
                    return
                if latest_lcd is None or camera.frame[0] != latest_lcd[0]:
                    lcd_counts[0] = lcd_counts.get(0, 0) + 1
                    lcd_sizes[0] = (camera.frame[1], camera.frame[2])
                latest_lcd = camera.frame

            def run_camera(instructions):
                camera.run(instructions)
                sync_lcd()

            def press_camera(key, **kwargs):
                camera.press(key, **kwargs)
                sync_lcd()

            from emulator.viewer.xpp.inputs import XppAdcInputs
            from tools.bringup.reference_inputs import _catalog_controls
            selected = _catalog_controls(firmware_entry, root=root)
            assert selected is not None, 'X-T20 has no selected physical-control catalog'
            inputs = XppAdcInputs(board, selected['physical_controls'], selected['control_ids'],
                facts['cfgdata_location'], options['xpp_adc']['samples'],
                firmware_id='xt20-211', body_id=selected['body']['id'],
                connections=selected['body']['connections'])

            boot_started = time.perf_counter()
            run_camera(300_000_000)
            for _ in range(5):
                run_camera(10_000_000)
            report['timings']['boot_to_rec_seconds'] = round(time.perf_counter() - boot_started, 3)
            assert board.read_physical(mode_address, 1)[0] == 3
            assert board.read_physical(menu_open_address, 1)[0] == 0
            menu_model = _menu_model(board, symbols['FM_XppFocal_menuModelProbe'])
            report['menu_model'] = menu_model
            assert menu_model['ready'] == 1 and menu_model['error'] == 0, menu_model
            assert menu_model['tabs'] == len(expected_rows), menu_model
            assert menu_model['rows'] == expected_rows, menu_model
            assert menu_model['labels'] == STOCK_IMAGE_QUALITY_ROWS, menu_model
            assert menu_model['labels'][:2] == ['IMAGE SIZE', 'IMAGE QUALITY'], menu_model
            # IMAGE QUALITY's value is its icon (the Fn chooser's FINE record),
            # not the caption text.
            assert menu_model['values'][1] == '', menu_model
            assert menu_model['value_vectors'][1] == 0xff000435, menu_model
            # Stock titles start with the tab's icon glyph (private use, U+F2xx).
            assert menu_model['titles'][0].endswith('IMAGE QUALITY SETTING'), menu_model
            assert latest_lcd is not None, 'no modeled LCD stock REC frame'
            baseline_stock_pixel = _stock_anchors(latest_lcd)
            stock_menu_node_before = words(menu_node_address, 1)[0]
            before_stock = snapshot('stock-before-input')

            closed_before = probe()
            press_camera('UP', after=0)
            closed_after_up = wait_control(closed_before, 2, 'UP, closed')
            observation = record_input('UP, closed', 2, closed_before, closed_after_up,
                                       expected_consumed=0)
            assert observation['press_reached_filter'], observation
            assert closed_after_up['closed_consumed'] == 0, closed_after_up
            run_camera(30_000_000)
            # UP in REC can open the stock Fn selector. Leave it before testing
            # the command dials with both menus closed.
            if board.read_physical(menu_open_address, 1)[0]:
                snapshot('after-up-stock-selector')
                press_camera('DISP_B', after=80_000_000)
                wait_lcd(lambda frame: not probe()['active']
                         and not board.read_physical(menu_open_address, 1)[0]
                         and _stock_anchors(frame) == baseline_stock_pixel,
                         'leave-stock-selector')
            closed_before_dial = probe()
            inputs.turn_dial('rear_command_dial', 1)
            run_camera(8_000_000)
            closed_after_dial = wait_control(closed_before_dial, 0x3d,
                                             'rear dial right, closed')
            observation = record_input('rear dial right, closed', 0x3d,
                closed_before_dial, closed_after_dial, expected_consumed=0)
            assert observation['press_reached_filter'], observation
            assert closed_after_dial['closed_consumed'] == 0, closed_after_dial
            run_camera(30_000_000)
            assert _stock_anchors(camera.frame) == baseline_stock_pixel
            snapshot('after-rear-dial-closed')
            snapshot('closed-keys-stock')

            closed_before_front = probe()
            inputs.turn_dial('front_command_dial', 1)
            run_camera(30_000_000)
            closed_after_front = wait_control(closed_before_front, 0x25,
                                              'front dial right, closed')
            observation = record_input('front dial right, closed', 0x25,
                closed_before_front, closed_after_front, expected_consumed=0)
            assert observation['press_reached_filter'], observation
            assert closed_after_front['closed_consumed'] == 0, closed_after_front
            snapshot('after-front-dial-closed')
            if board.read_physical(menu_open_address, 1)[0]:
                press_camera('DISP_B', after=80_000_000)
                assert board.read_physical(mode_address, 1)[0] == 3
                assert board.read_physical(menu_open_address, 1)[0] == 0
            stock_menu_node_before = words(menu_node_address, 1)[0]
            snapshot('stock-before-open')

            entry_before = probe()
            press_camera('EXE_M', after=80_000_000)
            # Option B: MENU also opens stock's menu beneath the page.
            opened = wait_lcd(lambda frame: _menu_visible(frame) and board.read_physical(menu_open_address, 1)[0] == 1,
                              'open-1', acknowledged=True)
            healthy(opened, True)
            record_input('MENU/OK entry', 1, entry_before, opened['probe'],
                         expected_consumed=0)
            assert opened['probe']['opens'] == entry_before['opens'] + 1, opened
            assert opened['probe']['focused'] == 0, opened
            assert opened['ui_mode'] == 3 and opened['native_menu_active'] == 1, opened
            assert opened['gl_stats']['render_width'] == WIDTH, opened
            assert opened['gl_stats']['render_height'] == HEIGHT, opened
            assert opened['ack_timeouts'] == 0, opened
            report['runtime_language_id'] = opened['probe']['language_id']

            sound_before = opened['probe']['sound_returns']
            navigation_start = board.instructions
            board.native.memory_watch_begin(merged_persistent_ranges, limit=500_000)
            try:
                focus_before = probe()['focused']
                stock_before = stock_row()
                press_camera('DOWN', hold=30_000_000, after=0)
                after_down = wait_lcd(lambda frame: probe()['focused'] == focus_before + 1,
                                      'move-down')['probe']
                assert after_down['focused'] == focus_before + 1, after_down
                rear_ack = words(ack_count_address, 1)[0]
                inputs.turn_dial('rear_command_dial', 1)
                run_camera(8_000_000)
                # The shared tree owns row focus over the parked stock menu.
                moved = wait_lcd(lambda frame: _menu_visible(frame)
                    and probe()['focused'] == focus_before + 2
                    and words(ack_count_address, 1)[0] > rear_ack,
                    'move-down-rear-dial', acknowledged=True)
                healthy(moved, True)
                assert stock_row() == stock_before, moved
                after_rear = moved['probe']
                report['rear_dial_rows'] = after_rear['focused'] - (focus_before + 1)
            finally:
                persistent_watch = board.native.memory_watch_state()
                board.native.memory_watch_end()
            assert persistent_watch.get('violation') is None, persistent_watch
            writes = [row for row in persistent_watch.get('records', [])
                      if 'write' in row.get('source', '')]
            navigation_end = board.instructions
            report['navigation_watch'] = dict(
                ranges=[[hex(low), hex(high)] for low, high in merged_persistent_ranges],
                start_instruction=navigation_start, end_instruction=navigation_end,
                accesses=len(persistent_watch.get('records', [])), records=persistent_watch.get('records', []),
                writes=writes, violation=persistent_watch.get('violation'))
            record_input('DOWN, open', 3, opened['probe'], after_down, expected_consumed=1)
            record_input('rear dial right, open', 0x3d, after_down, after_rear,
                         expected_consumed=1)
            report['timings']['navigation_instruction_delta'] = navigation_end - navigation_start

            for control, code in [('UP', 2), ('DOWN', 3), ('LEFT', 4), ('RIGHT', 5)]:
                before = probe()
                press_camera(control, after=0)
                after = wait_control(before, code, f'{control}, open', wait_release=True)
                observation = record_input(f'{control}, open', code, before, after,
                                           expected_consumed=1)
                assert observation['press_reached_filter'], observation

            for steps, code, direction in [(1, 0x25, 'right'), (-1, 0x24, 'left')]:
                before = probe()
                inputs.turn_dial('front_command_dial', steps)
                run_camera(8_000_000)
                after = wait_control(before, code, f'front dial {direction}, open')
                observation = record_input(f'front dial {direction}, open', code, before, after,
                                           expected_consumed=1)
                assert observation['press_reached_filter'], observation
                assert after['active'] == 1, after

            before_rear_left = probe()
            inputs.turn_dial('rear_command_dial', -1)
            run_camera(8_000_000)
            after_rear_left = wait_control(before_rear_left, 0x3c,
                                           'rear dial left, open')
            observation = record_input('rear dial left, open', 0x3c,
                before_rear_left, after_rear_left, expected_consumed=1)
            assert observation['press_reached_filter'], observation

            before_q = probe()
            press_camera('K_Q', after=0)
            after_q = wait_control(before_q, 42, 'Q press, open')
            run_camera(10_000_000)
            after_q = probe()
            q_observation = record_input('Q press/release, open', 42, before_q, after_q,
                                         expected_consumed=1)
            assert q_observation['press_reached_filter'], q_observation
            assert after_q['quick_menu_consumed'] > before_q['quick_menu_consumed'], after_q
            assert after_q['active'] == 1 and q_observation['consumed'] == 1, after_q
            if not q_observation['release_reached_filter']:
                report['unchecked_inputs'].append(dict(control='Q release', code=42, phase=0x80,
                    reason='release did not reach the root filter in this emulator run'))

            before_rear_push = probe()
            press_camera('CMD2_PUSH', after=0)
            after_rear_push = wait_control(before_rear_push, 8223,
                                           'rear dial push, open', optional=True, limit=8)
            rear_push_observation = record_input('rear dial push, open', 8223,
                before_rear_push, after_rear_push)
            if not rear_push_observation['reached_filter']:
                report['unchecked_inputs'].append(dict(control='rear dial push', code=8223,
                    reason='no matching key event reached the root filter in this emulator run'))
            assert after_rear_push['active'] == 1, after_rear_push

            back_before = probe()
            press_camera('DISP_B', after=80_000_000)
            closed = wait_lcd(lambda frame: probe()['active'] == 0 and not _menu_visible(frame)
                and not focal_scanout() and board.read_physical(menu_open_address, 1)[0] == 0
                and runtime()['laid_out'] == runtime()['presented'] == 0
                and words(gl_state_address, 1)[0] != 1  # GL done closing
                and _stock_anchors(frame) == baseline_stock_pixel,  # stock's screen on the LCD
                'close-back')
            healthy(closed, False)
            record_input('DISP/BACK', 9, back_before, closed['probe'], expected_consumed=1)
            assert closed['probe']['closes'] == back_before['closes'] + 1, closed
            assert closed['probe']['active'] == 0, closed
            assert closed['runtime']['laid_out'] == closed['runtime']['presented'] == 0, closed
            assert closed['osd_publish_active'] == 0, closed
            assert closed['gl_state'] in (0, 2), closed
            assert closed['lcd']['stock_anchors'] == baseline_stock_pixel, closed
            assert closed['native_menu_active'] == 0, closed
            # Stock's menu ran beneath the page and keeps its last table (option B).
            report['stock_menu_table_after_closed'] = closed['native_menu_table']

            reopen_before = probe()
            press_camera('EXE_M', after=80_000_000)
            reopened = wait_lcd(lambda frame: _menu_visible(frame) and board.read_physical(menu_open_address, 1)[0] == 1,
                                'open-2', acknowledged=True)
            healthy(reopened, True)
            record_input('MENU/OK reopen', 1, reopen_before, reopened['probe'],
                         expected_consumed=0)
            # The page reopens where stock's menu remembers its position.
            report['reopened_focus'] = reopened['probe']['focused']
            assert reopened['probe']['opens'] == reopen_before['opens'] + 1, reopened
            assert reopened['probe']['closes'] == reopen_before['closes'], reopened
            assert reopened['probe']['active'] == 1, reopened

            # Milestone 2: the Image Quality page applies a stock film through the stock
            # SETPARAM path; every persistent write while it applies comes from stock code.
            def quality():
                w = words(quality_probe_address, 31 + 6 * 32)
                films = w[28]
                return dict(ready=w[0], error=w[1], page=w[2], setting=w[3], choice_index=w[8],
                            choice_key=w[9], last_applied=w[12], apply_count=w[13],
                            effective_values=list(w[23:25]), option_counts=list(w[27:29]),
                            allowed_counts=list(w[29:31]),
                            film_keys=list(w[63:63 + films]),
                            film_resources=list(w[127:127 + films]),
                            film_allowed=list(w[191:191 + films]))

            def save_lcd(name):
                from PIL import Image
                Image.frombytes('RGBA', latest_lcd[1:3], latest_lcd[3]).save(output / f'{name}.png')

            q0 = quality()
            assert q0['ready'] == 1 and q0['error'] == 0 and q0['page'] == 0, q0
            assert q0['option_counts'] == [0, 0], q0
            report['image_quality'] = dict(start=q0)
            save_lcd('m2-root')

            # FILM SIMULATION is the fourth row of IMAGE QUALITY SETTING; stock's
            # cursor (and so the page's focus) starts where stock remembers it.
            menu_state = struct.unpack('<7I', board.read_physical(symbols['FM_XppFocal_menuState'], 28))
            assert menu_state[0] == 0 and menu_state[3] == 0, menu_state  # tab 0, rows focused
            for _ in range(8):
                if probe()['focused'] == 3:
                    break
                step = 'DOWN' if probe()['focused'] < 3 else 'UP'
                focus_ack = words(ack_count_address, 1)[0]
                target_row = probe()['focused'] + (1 if step == 'DOWN' else -1)
                press_camera(step, after=40_000_000)
                focused_film = wait_lcd(lambda frame, row=target_row: probe()['focused'] == row
                    and words(ack_count_address, 1)[0] > focus_ack, f'm2-focus-{target_row}',
                    acknowledged=True)
            assert probe()['focused'] == 3, probe()
            focused_film = wait_lcd(lambda frame: probe()['focused'] == 3, 'm2-focus-film',
                                    acknowledged=True)
            healthy(focused_film, True)
            save_lcd('m2-root-film')
            menu_pixels = latest_lcd[3]
            choices_ack = words(ack_count_address, 1)[0]
            press_camera('EXE_M', after=80_000_000)
            choices = wait_lcd(lambda frame: quality()['page'] == 2
                and _menu_visible(frame) and frame[3] != menu_pixels
                and words(ack_count_address, 1)[0] > choices_ack, 'm2-film-choices', acknowledged=True)
            healthy(choices, True)
            q_choices = quality()
            assert q_choices['setting'] == 1, q_choices
            assert q_choices['choice_key'] == q0['effective_values'][1], q_choices
            assert q_choices['option_counts'][1] >= 7, q_choices
            # Stock offers every ACROS and Monochrome filter with its parent row.
            assert q_choices['allowed_counts'][1] == q_choices['option_counts'][1], q_choices
            assert len(set(q_choices['film_resources'])) == len(q_choices['film_resources']), q_choices
            save_lcd('m2-film-choices')
            choice_pixels = latest_lcd[3]
            cursor_ack = words(ack_count_address, 1)[0]
            press_camera('DOWN', after=40_000_000)
            moved_choice = wait_lcd(lambda frame: quality()['page'] == 2
                and quality()['choice_index'] != q_choices['choice_index']
                and frame[3] != choice_pixels
                and words(ack_count_address, 1)[0] > cursor_ack, 'm2-film-moved', acknowledged=True)
            healthy(moved_choice, True)
            q_next = quality()
            assert q_next['page'] == 2 and q_next['choice_key'] != q0['effective_values'][1], q_next
            target_film = q_next['choice_key']
            named_ranges = {name: (int(row['address'], 0), int(row['size'], 0))
                            for name, row in target['audit']['persistent'].items()}
            read_ranges = lambda: {name: board.read_physical(a, n)
                                   for name, (a, n) in named_ranges.items()}
            persistent_before = read_ranges()
            board.native.memory_watch_begin(merged_persistent_ranges, limit=500_000)
            try:
                apply_ack = words(ack_count_address, 1)[0]
                press_camera('EXE_M', after=80_000_000)
                applied = wait_lcd(lambda frame: quality()['page'] == 0
                    and quality()['effective_values'][1] == target_film
                    and _menu_visible(frame)
                    and words(ack_count_address, 1)[0] > apply_ack, 'm2-film-applied',
                    acknowledged=True)
            finally:
                apply_watch = board.native.memory_watch_state()
                board.native.memory_watch_end()
            healthy(applied, True)
            q_applied = quality()
            assert q_applied['apply_count'] == 1 and q_applied['last_applied'] == target_film, q_applied
            assert apply_watch.get('violation') is None, apply_watch
            apply_writes = [row for row in apply_watch.get('records', [])
                            if 'write' in row.get('source', '')]
            mod_writes = [row for row in apply_writes
                          if row.get('pc') is not None and code_low <= row['pc'] < code_high]
            assert not mod_writes, mod_writes[:5]
            assert applied['ui_mode'] == 3 and applied['native_menu_active'] == 1, applied
            save_lcd('m2-film-applied')
            persistent_after = read_ranges()
            report['image_quality']['persistent_changes'] = {
                name: [hex(i) for i in range(len(persistent_before[name]))
                       if persistent_before[name][i] != persistent_after[name][i]]
                for name in named_ranges}
            report['image_quality'].update(choices=q_choices, applied=q_applied,
                target_film=target_film, apply_writes=len(apply_writes),
                apply_write_pcs=sorted({hex(row['pc']) for row in apply_writes
                                        if row.get('pc') is not None}))
            receipt.write_text(json.dumps(report, indent=2) + '\n')

            # The shutter and PLAY exits: test_xt20_page_exits_native.py (the 60 CPU
            # second Focalized UI limit). Here BACK closes the page after the apply.
            back_before = probe()
            press_camera('DISP_B', after=80_000_000)
            final = wait_lcd(lambda frame: probe()['active'] == 0 and not _menu_visible(frame)
                and not focal_scanout() and board.read_physical(menu_open_address, 1)[0] == 0
                and runtime()['laid_out'] == runtime()['presented'] == 0
                and words(gl_state_address, 1)[0] != 1,  # GL done closing
                'close-after-apply')
            healthy(final, False)
            record_input('DISP/BACK after apply', 9, back_before, final['probe'],
                         expected_consumed=1)
            persistent_end = read_ranges()
            report['image_quality']['persistent_changes_at_end'] = {
                name: [hex(i) for i in range(len(persistent_before[name]))
                       if persistent_before[name][i] != persistent_end[name][i]]
                for name in named_ranges}
            assert final['probe']['opens'] == back_before['opens'], final
            assert final['probe']['closes'] == back_before['closes'] + 1, final
            assert final['ui_mode'] == 3 and final['native_menu_active'] == 0, final
            # Stock's menu ran beneath the page and keeps its last table (option B).
            report['stock_menu_table_after_final'] = final['native_menu_table']

            report['unchecked_inputs'] = list(dict.fromkeys(
                tuple(sorted(row.items())) for row in report['unchecked_inputs']))
            report['unchecked_inputs'] = [dict(row) for row in report['unchecked_inputs']]
            report['timings']['emulator_and_inputs_seconds'] = round(
                time.perf_counter() - boot_started, 3)
            report['timings']['total_seconds'] = round(time.perf_counter() - task_started, 3)
            report['instructions'] = board.instructions
            report['firmware_sha256'] = manifest['firmware_sha256']
            report['ffboot_sha256'] = hashlib.sha256(ffboot).hexdigest()
            report['failure'] = None
            receipt.write_text(json.dumps(report, indent=2) + '\n')
        except BaseException as error:
            report['failure'] = str(error)
            report['instructions'] = board.instructions
            report['probe_final'] = probe()
            report['quality_final'] = words(quality_probe_address, 31)
            report['runtime_final'] = runtime()
            report['gl_state_final'] = words(gl_state_address, 1)[0]
            report['gl_stats_final'] = gl_stats()
            report['ack_final'] = dict(count=words(ack_count_address, 1)[0],
                sequence=words(ack_sequence_address, 1)[0], copied=words(copied_address, 1)[0],
                published=words(published_address, 1)[0],
                timeouts=words(ack_timeout_address, 1)[0])
            if 'FM_glyphFailure' in symbols:
                report['glyph_failure'] = dict(zip('count code size reason width height'.split(),
                    words(symbols['FM_glyphFailure'], 6)))
            if latest_lcd:
                report['lcd_final'] = dict(sequence=latest_lcd[0], width=latest_lcd[1],
                    height=latest_lcd[2], menu_visible=_menu_visible(latest_lcd),
                    stock_anchors=_stock_anchors(latest_lcd))
            receipt.write_text(json.dumps(report, indent=2) + '\n')
            raise

