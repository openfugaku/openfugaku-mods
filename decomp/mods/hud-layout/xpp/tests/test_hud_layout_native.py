"""Native X-T20 HUD presets: apply both choices and inspect the resulting draws."""
from collections import Counter
from contextlib import contextmanager
from hashlib import sha256
import json
from pathlib import Path
import struct
import time

from PIL import Image
import pytest

from decomp.tools import mod_ninja_xpp
from tools import firmware_registry as registry
from tools.sd_boot import xpp_audit_run as audit, xpp_availability, xpp_mods
from tools.verify_sd_boot_v1_xpp_emulator import ready_board
from fujimod.emulator.registers import LR, R0, R1, R2, R3, SP

from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, POLL_COUNTER, available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE
from decomp.mods.lib.menu.xpp.tests.test_iq_pages import RELEASE, TAB_BAR, iq_camera, label_rows, label_text, press_once, rows
from decomp.mods.lib.menu.xpp.tests.test_nested_pages import select_row
from tools import stock_facts

REQUEST = mod_ninja_xpp.Request(
    tuple(xpp_availability.build_directory(name, 'xt20-211') for name in RELEASE),
    target='xt20-211', region='located-0')
BATTERY = frozenset((*range(0xff0000fe, 0xff000103), 0xff00008a))
FILM = range(0xff000236, 0xff000244)
LEGACY_SETTINGS = {
    'hud-layout': {'layout': 'Stock'},
    'menu': {'style': 'x100vi'},
    'screen': {'desqueeze': '1.5x', 'surround': 'semi_transparent'},
    'save_data': {'date_folders': True, 'date_card_name': False},
}


class HudCamera(Camera):
    observe_instruction = None

    def run(self, instructions):
        if self.observe_instruction is None:
            super().run(instructions)
            return
        target = self.board.instructions + instructions
        while self.board.instructions < target:
            self.board.run(min(1_000_000, target - self.board.instructions))
            assert self.board.failure is None, self.board.failure
            while event := self.board.native.instruction_event():
                self.observe_instruction(*event)
                self.board.native.instruction_resume(*event)
            for output, sequence, width, height, rgba in self.board.native.take_frames():
                if output == audit.LCD:
                    self.frame = (sequence, width, height, bytes(rgba))


@pytest.fixture
def hud_camera():
    reason = available()
    if reason:
        pytest.skip(reason)
    build = mod_ninja_xpp.build(REQUEST)
    output = registry.ROOT / 'out/hud-layout-graphs' / str(time.time_ns())
    output.mkdir(parents=True)
    xpp_mods.compose_card('xt20-211', build, output / 'sd-card')
    card = output / 'sd-card'
    manifest = json.loads((card / 'manifest.json').read_text())
    ffboot = (card / 'ffboot.bin').read_bytes()
    settings = json.dumps(LEGACY_SETTINGS).encode()
    board, options, result = ready_board('xt20-211', ffboot, audit.REC_BUDGET,
                                  card_files={'FUJIMOD/SETTINGS.JSN': settings})
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    facts = json.loads(stock_facts.firmware_file(registry.load('xt20-211'), 'facts.json').read_text())['facts']
    camera = HudCamera(board, facts, options['xpp_adc']['samples'])
    camera.root = output
    camera.hud_image_metadata = dict(delivery="composed full-image SD card",
        ffboot_sha256=manifest['files']['ffboot.bin']['sha256'],
        mods_elf_sha256=sha256((build / "mods.elf").read_bytes()).hexdigest())
    camera.symbols = dict(xpp_mods.load_target('xt20-211')['symbols'], **manifest['symbols'])
    camera.symbols = {name: audit.number(value) for name, value in camera.symbols.items()}
    capacity = xpp_mods.load_target('xt20-211')['menu_layout']['capacity']
    camera.label_count = capacity['entries'] + capacity['value_pool'] + 2 * capacity['pages']
    try:
        camera.focus_manual()
        camera.run(400_000_000)
        yield camera
    finally:
        board.close()


def open_tab(camera, index):
    table = rows(camera, TAB_BAR)[index][1]
    press_once(camera, 'EXE_M')
    if camera.word(NODE) != table:
        if camera.word(NODE) != TAB_BAR:
            press_once(camera, 'LEFT')
        select_row(camera, TAB_BAR, index)
        press_once(camera, 'RIGHT')
    assert camera.word(NODE) == table
    return table


def close_menu(camera):
    def shutter(released):
        camera.board.native.xpp_gpio_input('gpio', *audit.S1, released)
        camera.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))

    # Stock S1 closes the menu even if it is still holding a navigation key.
    try:
        shutter(False)
        camera.run(100_000_000)
    finally:
        shutter(True)
    for _ in range(5):
        camera.run(100_000_000)
        if (camera.word(NODE + 0x850) & 0xff) == 0 and (
                camera.word(camera.symbols['ui_mode']) & 0xff) == 3:
            return
    raise AssertionError('S1 did not return to REC')


def child_row(camera, table, child):
    matches = [index for index, (_, pointer) in enumerate(rows(camera, table)) if pointer == child]
    assert len(matches) == 1, (hex(table), hex(child), matches)
    return matches[0]


def stock_film(camera):
    """Select stock CLASSIC CHROME through its native picker; JSON owns added films only."""
    iq = open_tab(camera, 0)
    picker = camera.symbols['recmenu_fsim_table']
    select_row(camera, iq, child_row(camera, iq, picker))
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == picker
    classic, = [index for index, (key, _) in enumerate(rows(camera, picker)) if key == 0xe]
    select_row(camera, picker, classic)
    camera.run(300_000_000)
    camera.save(camera.root / 'hud-stock-film-picker.png')
    press_once(camera, 'EXE_M')
    assert camera.word(NODE) == iq
    close_menu(camera)


def setup_screen(camera):
    setup = open_tab(camera, 5)
    page = camera.symbols['setup_show_table']
    choose_row = child_row(camera, setup, page)
    select_row(camera, setup, choose_row)
    press_once(camera, 'RIGHT')
    assert camera.word(NODE) == page
    return page


def section_row(camera, page, caption, label_word=2):
    resources = camera.word(page + 0x14)
    return next(row for row in range(len(rows(camera, page)))
                if label_text(camera, camera.word(resources + row * 48 + 4 * label_word)) == caption)


def choose_layout(camera, index):
    page = setup_screen(camera)
    row = section_row(camera, page, 'HUD LAYOUT')
    select_row(camera, page, row)
    press_once(camera, 'RIGHT')
    popup = camera.word(NODE)
    assert label_rows(camera, popup) == ['STOCK', 'PHONE']
    select_row(camera, popup, index)
    press_once(camera, 'EXE_M')
    assert camera.word(NODE) == page
    assert camera.word(camera.symbols['hud_layout_phone']) == index
    close_menu(camera)


def check_raw_view_assist(camera):
    page = setup_screen(camera)
    select_row(camera, page, section_row(camera, page, 'RAW VIEW ASSIST'))
    press_once(camera, 'RIGHT')
    popup = camera.word(NODE)
    assert label_rows(camera, popup) == ['OFF', 'ON']
    enabled = camera.symbols['raw_view_enabled']
    assert camera.word(enabled) == 0
    select_row(camera, popup, 1)
    assert camera.word(enabled) == 1
    camera.run(300_000_000)
    camera.save(camera.root / 'raw-view-assist-choices.png')
    press_once(camera, 'DISP_B')
    assert camera.word(NODE) == page and camera.word(enabled) == 0
    for value in (1, 0):
        before = camera.word(camera.symbols['film_live_refresh_requested'])
        press_once(camera, 'RIGHT')
        select_row(camera, popup, value)
        press_once(camera, 'EXE_M')
        assert camera.word(NODE) == page and camera.word(enabled) == value
        close_menu(camera)
        for _ in range(8):
            camera.run(100_000_000)
            requested = camera.word(camera.symbols['film_live_refresh_requested'])
            completed = camera.word(camera.symbols['film_live_refresh_completed'])
            if requested > before and completed == requested:
                break
        assert requested > before and completed == requested
        if value:
            page = setup_screen(camera)
            select_row(camera, page, section_row(camera, page, 'RAW VIEW ASSIST'))


def check_desqueeze(camera):
    shooting = open_tab(camera, 2)
    mount_row = next(i for i, (key, _) in enumerate(rows(camera, shooting)) if key == 0x0b)
    desqueeze_row = section_row(camera, shooting, 'DESQUEEZE', label_word=1)
    assert desqueeze_row == mount_row + 1
    select_row(camera, shooting, desqueeze_row)
    press_once(camera, 'RIGHT')
    popup = camera.word(NODE)
    assert label_rows(camera, popup) == ['OFF', '1.25x', '1.33x', '1.50x', '1.60x', '1.80x', '2.00x']
    for index, ratio in enumerate((0, 125, 133, 150, 160, 180, 200)):
        select_row(camera, popup, index)
        assert camera.word(camera.symbols['shape_desqueeze']) == ratio
    press_once(camera, 'DISP_B')
    assert camera.word(NODE) == shooting and camera.word(camera.symbols['shape_desqueeze']) == 150
    close_menu(camera)


@contextmanager
def observe_packets(camera):
    """Observe final stock arguments at the two draw sites."""
    packet_pc = camera.symbols['osd_line_object_draw'] + 4
    sprite_pc = camera.symbols['icon_draw_e'] + 4
    board = camera.board
    observed = Counter()

    def instruction(core, pc):
        mode = camera.word(camera.symbols['ui_mode']) & 0xff
        screen = int.from_bytes(board.read_memory(camera.symbols['osd_current_screen'], 2, core),
                                'little')
        if mode != 3 or screen != 0x2b or camera.word(camera.symbols['menu_open']) & 0xff:
            return
        read = board.cpus[core].reg_read
        if pc == packet_pc:
            raw = bytes(board.read_memory(read(R0), 0x54, core))
            resource = struct.unpack_from('<I', raw, 4)[0]
            x, y, ox, oy, w, h = struct.unpack_from('<hhhhHH', raw, 16)
            key = ('packet', resource, x + ox, y + oy, w, h, 0)
        else:
            # The verified displaced PUSH saves nine registers before +4.
            resource = int.from_bytes(board.read_memory(read(SP) + 36, 4, core), 'little')
            key = ('sprite', resource, read(R0), read(R1), read(R2), read(R3), read(LR))
        if len(observed) >= 400 and key not in observed:
            raise AssertionError('HUD observation bound exceeded')
        observed[key] += 1

    camera.observe_instruction = instruction
    for core in (0, 1):
        board.native.instruction_points(core, sorted((packet_pc, sprite_pc)))
    try:
        yield observed
    finally:
        camera.observe_instruction = None
        for core in (0, 1):
            board.native.instruction_points(core, [])


def ink(camera, box):
    _, width, height, pixels = camera.frame
    image = Image.frombytes('RGBA', (width, height), pixels, 'raw', 'BGRA').convert('RGB')
    x, y, w, h = box
    return sum(max(pixel) >= 180 for pixel in image.crop((x, y, x + w, y + h)).get_flattened_data())


@pytest.mark.parametrize(
    'iq_camera', [('release', {'FUJIMOD/SETTINGS.JSN': json.dumps(LEGACY_SETTINGS).encode()})],
    ids=['saved-display-settings'], indirect=True,
)
@pytest.mark.timeout(600, method='thread')
def test_native_display_choices_with_saved_settings(iq_camera):
    camera = iq_camera
    # These values predate the X-T20 menu labels and must still load verbatim.
    expected_legacy_values = {
        'hud_layout_phone': 0,
        'menu_theme_selected': 1,
        'shape_desqueeze': 150,
        'shape_surround_view': 1,
        'save_data_date_folders': 1,
        'save_data_date_card_name': 0,
    }
    for symbol, value in expected_legacy_values.items():
        assert camera.word(camera.symbols[symbol]) == value, symbol
    check_desqueeze(camera)
    check_raw_view_assist(camera)


@pytest.mark.ninja_build(REQUEST)
@pytest.mark.slow
@pytest.mark.timeout(1800, method='thread')
def test_native_hud_layout_placements(hud_camera):
    camera = hud_camera
    assert camera.word(camera.symbols['hud_layout_phone']) == 0
    stock_film(camera)
    evidence = dict(image=camera.hud_image_metadata, firmware_id='xt20-211', selection=RELEASE,
                    observed_pcs=dict(packet_stock=hex(camera.symbols['osd_line_object_draw'] + 4),
                                      sprite_stock=hex(camera.symbols['icon_draw_e'] + 4)),
                    execution_policy='exact', persistent_store_recording=False,
                    ram_patches=[], scratch_buffers=[], input_aids=[dict(address=hex(POLL_COUNTER), value=8,
                                    bytes=4, source='Camera.press GPIO/ADC polling aid')],
                    callee_stubs=[], rom_substitutions=[],
                    states=[])
    try:
        for name, preset in (('standard', 0), ('compact', 1), ('standard-restored', 0)):
            choose_layout(camera, preset)
            with observe_packets(camera) as packets:
                before = [camera.word(camera.symbols['FM_StockDisplay_cornerMoves'] + 4 * index) for index in range(3)]
                camera.run(600_000_000)
                camera.save(camera.root / f'hud-{name}.png')
                after = [camera.word(camera.symbols['FM_StockDisplay_cornerMoves'] + 4 * index) for index in range(3)]
            expected = dict(battery=[680, 16, 30, 14] if preset else [587, 444, 30, 14],
                            film=[682, 434, 36, 36] if preset else [682, 204, 36, 36])
            found = {item: [list(key[2:6]) for key in packets if key[0] == 'packet' and
                           key[1] in (BATTERY if item == 'battery' else FILM)]
                     for item in expected}
            assert all(found[item] and all(box == expected[item] for box in found[item])
                       for item in expected), (name, found, expected, packets)
            assert all(ink(camera, box) > 12 for box in expected.values()), (name, expected)
            if preset:
                assert sum(after[:2]) > sum(before[:2]) and after[2] > before[2], (before, after)
            else:
                assert after == before, (before, after)
            saved = bytes(camera.board.native.card_read('sd', 'FUJIMOD/SETTINGS.JSN'))
            stored = json.loads(saved).get('hud-layout', {}).get('layout', 'Phone')
            assert stored.casefold() == ('phone' if preset else 'stock'), stored
            evidence['states'].append(dict(name=name, preset=preset, expected=expected,
                packets=[dict(source=k[0], resource=hex(k[1]), box=list(k[2:6]), caller=hex(k[6]), count=v)
                         for k, v in sorted(packets.items())],
                moves_before=before, moves_after=after,
                incremental_moves=camera.word(camera.symbols['FM_StockDisplay_cornerSpriteMoves']),
                lcd_sequence=camera.frame[0], settings_sha256=sha256(saved).hexdigest()))
        evidence['complete'] = True
    finally:
        (camera.root / 'hud-layout.json').write_text(json.dumps(evidence, indent=2) + '\n')
