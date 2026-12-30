"""Native X-T20 RAW preference, quality fallback and queued metering policy.

No RAW clipping calibration is claimed by this emulator check.
"""
from pathlib import Path
import sys
import struct
import json
from io import BytesIO

import pytest

ROOT = Path(__file__).resolve().parents[7]
HELPERS = ROOT / 'decomp/mods/highlight-meter/xpp/tests'
# Unique import name: this file also has a selection_graph name.
import importlib.util
from tools import stock_facts
spec = importlib.util.spec_from_file_location('highlight_graph', HELPERS / 'selection_graph.py')
graph = importlib.util.module_from_spec(spec)
spec.loader.exec_module(graph)

pytestmark = pytest.mark.timeout(2400, method='thread')
MOD = ROOT / 'decomp/mods/raw-exposure'


def input_byte(camera, name):
    address = int(graph.xpp_mods.load_target(graph.FIRMWARE)['symbols'][name], 16)
    return camera.board.read_physical(address, 1)[0]


def commit_popup(camera, popup, *, leave=True):
    """Require native MENU/OK completion before BACK closes the parent menu."""
    for _ in range(4):
        graph.step(camera, 'EXE_M', hold=15_000_000)
        if camera.word(graph.NODE) != popup or not camera.word(graph.NODE + 0x850) & 0xff:
            break
        camera.run(50_000_000)
    assert camera.word(graph.NODE) != popup or not camera.word(graph.NODE + 0x850) & 0xff
    if leave:
        graph.leave_menu(camera)


def quality(camera, row):
    graph.leave_menu(camera)
    graph.step(camera, 'EXE_M')
    for _ in range(6):
        if camera.word(graph.NODE) == graph.TAB_BAR:
            break
        graph.step(camera, 'LEFT')
    assert camera.word(graph.NODE) == graph.TAB_BAR
    graph.go_to(camera, graph.TAB_BAR, 0)
    graph.step(camera, 'RIGHT')
    graph.go_to(camera, 0xea38e4, 1)
    graph.step(camera, 'RIGHT')
    assert camera.word(graph.NODE) == 0xec1c60
    assert graph.table_rows(camera, 0xec1c60) == [0, 1, 2, 3, 4]
    graph.move_to_row(camera, row)
    commit_popup(camera, 0xec1c60)
    expected_raw = (0, 0, 2, 2, 1)[row]
    for _ in range(10):
        camera.run(50_000_000)
        stored = camera.board.read_physical(0x114c36c + 0x11d, 1)[0]
        if stored == row and input_byte(camera, 'input_ccd_raw') == expected_raw:
            break
    # Existing stock-choice quality evidence: bank0 +0x11d holds the row key.
    stored = camera.board.read_physical(0x114c36c + 0x11d, 1)[0]
    assert stored == row, (row, stored, input_byte(camera, 'input_ccd_raw'))
    assert input_byte(camera, 'input_ccd_raw') == expected_raw



def select(camera, row, selected):
    graph.leave_menu(camera)
    graph.open_rec_photometry(camera, extra_keys=(5, 6))
    graph.move_to_row(camera, row)
    assert graph.selected(camera) == selected
    if selected == 2:
        camera.run(300_000_000)
        camera.save(camera.root / 'raw-highlight-picker.png')
    commit_popup(camera, graph.PHOTOMETRY_TABLE)
    camera.run(100_000_000)
    assert graph.carrier(camera) == 0


def metering_tag(camera):
    from PIL import Image
    with Image.open(BytesIO(camera.shoot())) as photo:
        return photo.getexif().get_ifd(0x8769)[0x9207]


def test_native_photometry_menu_glyphs(tmp_path):
    """The native popup and current-value cell show the selected metering artwork."""
    from PIL import Image

    if reason := graph.available():
        pytest.skip(reason)
    camera, _, _ = graph.make_camera(tmp_path, mods=[MOD])

    def capture(name):
        camera.run(300_000_000)
        path = tmp_path / f'{name}.png'
        camera.save(path)
        with Image.open(path) as image:
            return image.convert('L')

    def mark(frame, box, background_x):
        background = frame.getpixel((background_x, (box[1] + box[3]) // 2))
        pixels = tuple(abs(pixel - background) > 45 for pixel in frame.crop(box).tobytes())
        assert sum(pixels) > 20, (box, background, sum(pixels))
        return pixels

    def chooser_mark(frame, y):
        # Require both bracket uprights at native positions: the drawn
        # 36x30 brackets' 4 px uprights at x 2..6 and 30..34 of the icon.
        # In cap8, an undecorated caption began here and could satisfy an
        # ink count.
        for x in (332, 360):
            bracket = mark(frame, (x, y - 13, x + 4, y + 13), 316)
            assert sum(bracket) >= 80, (x, y, sum(bracket))
        return mark(frame, (336, y - 13, 360, y + 13), 316)

    try:
        camera.run(400_000_000)
        graph.assert_clean_status(camera)
        quality(camera, 2)
        graph.open_rec_photometry(camera, extra_keys=(5, 6))
        picker = capture('photometry-native-chooser')

        # The native popup starts with MULTI at y=108 and has a 48-pixel
        # pitch. Test only the center of the glyph well to exclude labels.
        chooser_marks = [mark(picker, (336, 95, 360, 121), 316)]
        chooser_marks.extend(chooser_mark(picker, y) for y in (300, 348))
        assert len(set(chooser_marks)) == 3

        value_marks = []
        selected_marks = []
        for row, selected, name in ((0, 0, 'multi'), (4, 1, 'highlight'), (5, 2, 'raw-highlight')):
            graph.move_to_row(camera, row)
            assert graph.selected(camera) == selected
            if row:
                y = 108 + 48 * row
                picker = capture(f'photometry-chooser-{name}')
                selected_marks.append(chooser_mark(picker, y))
            commit_popup(camera, graph.PHOTOMETRY_TABLE, leave=False)
            assert camera.word(graph.NODE) == graph.SHOOTING_TABLE
            # Native input updates the menu node before the popup compositor
            # finishes its transition. The parent row's opaque band is the
            # display boundary established by test_menu_rendering.py.
            for _ in range(10):
                if camera.pixel(589, 275)[0] >= 128:
                    break
                camera.run(100_000_000)
            value = capture(f'photometry-value-{name}')
            assert value.getpixel((589, 275)) >= 128
            # The value cell uses its own native badge. Check the center of
            # the brackets where the mode's symbol is drawn.
            value_marks.append(mark(value, (541, 263, 564, 289), 589))
            if row != 5:
                graph.step(camera, 'RIGHT')
                assert camera.word(graph.NODE) == graph.PHOTOMETRY_TABLE
        assert len(set(value_marks)) == 3
        assert len(set(selected_marks)) == 2
        graph.assert_clean_status(camera)
    finally:
        camera.board.close()


def test_standard_rec_photometry_glyphs(tmp_path):
    """Both mod settings replace MULTI inside the standard LCD's native slot."""
    from fujimod.emulator.registers import R0
    from PIL import Image

    if reason := graph.available():
        pytest.skip(reason)
    camera, _, _ = graph.make_camera(tmp_path, mods=[MOD])
    symbols = camera.symbols
    target = graph.xpp_mods.load_target(graph.FIRMWARE)['symbols']
    stock_draw = int(target['osd_line_object_draw'], 16) + 4
    current_screen = int(target['osd_current_screen'], 16)

    def capture(name, icon):
        seen = set()

        def observe(core, pc):
            assert pc == stock_draw
            address = camera.board.cpus[core].reg_read(R0)
            raw = camera.board.read_memory(address, 0x1C, core)
            if raw[12] != 7:
                return
            x, y, dx, dy, width, height = struct.unpack_from('<6h', raw, 16)
            if (x + dx, y + dy, width, height) == (140, 439, 30, 25):
                seen.add(struct.unpack_from('<I', raw, 4)[0])

        assert camera.word(current_screen) & 0xFFFF == 0x2B
        board = camera.board
        for core in (0, 1):
            board.native.instruction_points(core, [stock_draw])
        try:
            end = board.instructions + 300_000_000
            while board.instructions < end:
                camera.run(1_000_000)
                while event := board.native.instruction_event():
                    observe(*event)
                    board.native.instruction_resume(*event)
        finally:
            for core in (0, 1):
                board.native.instruction_points(core, [])
        assert seen == {icon}, (name, seen, hex(icon))
        path = camera.root / f'{name}.png'
        camera.save(path)
        with Image.open(path) as frame:
            return frame.crop((138, 437, 173, 467)).tobytes()

    def icon_id(name):
        return 0xFF000ADC + (symbols[name] - symbols['xpp_icon_table']) // 12

    try:
        camera.run(400_000_000)
        graph.assert_clean_status(camera)
        quality(camera, 2)
        frames = [capture('multi-rec', 0xFF000161)]
        select(camera, 4, 1)
        frames.append(capture('highlight-rec', icon_id('highlight_xpp_standard_status_icon')))
        select(camera, 5, 2)
        frames.append(capture('raw-highlight-rec', icon_id('raw_highlight_xpp_standard_status_icon')))
        assert len(set(frames)) == 3
    finally:
        camera.board.close()


def test_raw_quality_fallback_native_commit_cancel_and_queued_policy(tmp_path):
    if reason := graph.available():
        pytest.skip(reason)
    camera, manifest, ffboot = graph.make_camera(tmp_path, mods=[MOD])
    try:
        assert {'raw-exposure', 'highlight-meter'} <= {m['name'] for m in manifest['mods']}
        camera.run(400_000_000)
        graph.assert_clean_status(camera)
        print('REC ready', flush=True)
        quality(camera, 2)  # native FINE+RAW
        assert input_byte(camera, 'input_ccd_raw') == 2
        select(camera, 4, 1)
        graph.verify_selected_policy_request(camera, 0x100)
        print('HIGHLIGHT report verified', flush=True)
        select(camera, 5, 2)
        assert input_byte(camera, 'input_drange') == 1
        assert input_byte(camera, 'input_iso') >= 11
        camera.save(tmp_path / 'raw-highlight-rec.png')
        graph.verify_selected_policy_request(camera, 0x200)
        grid = struct.unpack('<256h', camera.board.read_physical(
            camera.symbols['FM_metering_xpp_report_grid'], 512))
        value = camera.word(camera.symbols['FM_metering_xpp_report_value'])
        if value >= 1 << 31:
            value -= 1 << 32
        assert value == max(grid) + 33  # unmeasured XPP offset is explicitly zero
        for _ in range(6):
            document = graph.card_file(camera, graph.SETTINGS)
            if document and graph.stock_choice_values(document).get('photometry') == 'raw-highlight':
                break
            camera.run(50_000_000)
        assert graph.stock_choice_values(document)['photometry'] == 'raw-highlight'
        print('RAW report math and persistence verified', flush=True)
        # Native cancel restores the logical preference, even with the same carrier.
        graph.open_rec_photometry(camera, extra_keys=(5, 6))
        graph.move_to_row(camera, 4)
        assert graph.selected(camera) == 1
        graph.tap(camera, 'DISP_B')
        graph.leave_menu(camera)
        assert graph.selected(camera) == 2
        for row, raw in ((0, 0), (1, 0), (2, 2), (3, 2), (4, 1)):
            print(f'quality row {row}', flush=True)
            quality(camera, row)
            assert input_byte(camera, 'input_ccd_raw') == raw
            assert graph.selected(camera) == 2
            graph.verify_selected_policy_request(camera, 0x200 if raw else 0x100)
            graph.open_rec_photometry(camera, extra_keys=(5, 6) if raw else (5,))
            assert graph.cursor(camera) == (5 if raw else 4)
            graph.tap(camera, 'DISP_B')
            graph.leave_menu(camera)
            assert graph.selected(camera) == 2
        # Explicit HIGHLIGHT replaces the remembered RAW preference.
        select(camera, 4, 1)
        quality(camera, 0)
        quality(camera, 2)
        assert graph.selected(camera) == 1
        graph.verify_selected_policy_request(camera, 0x100)
        graph.assert_clean_status(camera)
        camera.board.close()
        camera = graph.reload_camera(tmp_path, manifest, ffboot, document)
        assert graph.selected(camera) == 2
        quality(camera, 2)
        graph.verify_selected_policy_request(camera, 0x200)
        graph.assert_clean_status(camera)
        print('SD reload restored RAW preference and report path', flush=True)
    finally:
        camera.board.close()


FINE_RAW_FRONTIER = pytest.mark.xfail(strict=True, reason=(
    'emulator model frontier: an unmodified stock card also refuses FINE+RAW at still-tone '
    'programming (test_unmodified_stock_fine_raw_capture_control); not a mod failure'))


@FINE_RAW_FRONTIER
@pytest.mark.parametrize('raw_policy', [False, True])
def test_fine_raw_capture_metadata(tmp_path, raw_policy):
    if reason := graph.available():
        pytest.skip(reason)
    camera, manifest, _ = graph.make_camera(tmp_path, mods=[MOD] if raw_policy else [graph.MOD])
    try:
        assert ('raw-exposure' in {m['name'] for m in manifest['mods']}) == raw_policy
        camera.run(400_000_000)
        quality(camera, 2)
        if raw_policy:
            select(camera, 5, 2)
        else:
            graph.open_rec_photometry(camera)
            graph.move_to_row(camera, 4)
            commit_popup(camera, graph.PHOTOMETRY_TABLE)
            assert graph.selected(camera) == 1
        assert metering_tag(camera) == (254 if raw_policy else 255)
        graph.assert_clean_status(camera)
    finally:
        camera.board.close()


def test_remembered_raw_with_jpeg_quality_captures_highlight_metadata(tmp_path):
    if reason := graph.available():
        pytest.skip(reason)
    camera, manifest, _ = graph.make_camera(tmp_path, mods=[MOD])
    try:
        assert {'raw-exposure', 'highlight-meter'} <= {m['name'] for m in manifest['mods']}
        camera.run(400_000_000)
        quality(camera, 2)
        select(camera, 5, 2)
        quality(camera, 0)
        assert graph.selected(camera) == 2
        graph.verify_selected_policy_request(camera, 0x100)
        assert metering_tag(camera) == 255
        graph.assert_clean_status(camera)
    finally:
        camera.board.close()


@FINE_RAW_FRONTIER
def test_unmodified_stock_fine_raw_capture_control(tmp_path):
    """Separate the strict development-model frontier from both mod policies."""
    if reason := graph.available():
        pytest.skip(reason)
    from tools.sd_boot.xpp_audit_run import stock_card
    stock_sd_card = stock_card(graph.FIRMWARE)
    board, options, boot = graph.verify.ready_board(graph.FIRMWARE, stock_sd_card.ffboot, 600_000_000)
    try:
        assert boot['failure'] is None and boot['rec_reached_at'] is not None, boot
        facts = json.loads(stock_facts.firmware_file(graph.registry.load(graph.FIRMWARE), 'facts.json').read_bytes())['facts']
        camera = graph.Camera(board, facts, options['xpp_adc']['samples'])
        camera.root, camera.symbols = tmp_path, {}
        camera.focus_manual()
        camera.run(400_000_000)
        quality(camera, 2)
        assert metering_tag(camera) == 5  # native MULTI, without any mod region or hooks
    finally:
        board.close()
