"""Native X-T20 handoffs start from the same settled REC menu checkpoint."""
from contextlib import nullcontext
import importlib.util
import json
import os
from pathlib import Path
import struct

import pytest

from decomp.mods.lib.tests import modtest
from decomp.mods.focalized_ui.tests.xt20_stock_tabs import STOCK_TABS
from tools import firmware_registry as registry
from tools import stock_facts

pytestmark = [
    pytest.mark.slow,
    pytest.mark.focalized_ui_cpu_seconds(75),
    pytest.mark.timeout(120),
]

# Tab, (raw row, destination table) pairs. FORMAT uses a dialog over USER
# SETTING, so the table remains 241. The test never accepts the dialog.
PROBE_HIDDEN = 42
PROBE_CONFIRMS = 56
# The dialog is up and the shared confirmation window asks for its answer.
PROBE_CONFIRM_OPEN = 59
COPYRIGHT_PATH = ((5, 246), (3, 363))
HANDOFF_ROUTES = [
    (0, ((17, 201), (0, 287), (3, 396)), 396),
    (0, ((17, 201), (0, 287), (5, 398), (4, 493)), 493),
    (1, ((2, 204),), 204),
    (3, ((0, 228),), 228),
    (5, ((0, 241), (0, 318)), 241),
    (5, ((0, 241), (4, 322)), 322),
    (5, ((3, 244), (0, 347)), 347),
    (5, ((6, 247), (1, 365)), 365),
    (5, ((6, 247), (3, 367)), 477),
    (5, ((6, 247), (0, 364), (0, 470), (0, 556)), 556),
    (5, ((6, 247), (0, 364), (0, 470), (1, 557)), 470),
    *((5, ((2, 243), (14, 346), (0, 457), (index, table)), 457)
      for index, table in enumerate(range(546, 550))),
]


class Menu:
    def __init__(self, camera, symbols, capture=None):
        self.camera = camera
        self.symbols = symbols
        self.capture = capture

    def words(self, symbol, count):
        return struct.unpack(
            f'<{count}I', self.camera.board.read_physical(self.symbols[symbol], count * 4))

    def focus(self):
        tab, _, _, rail, _, _, _, child, _, raw, rows = self.words(
            'FM_XppFocal_menuState', 11)
        return tab, rail, child, raw, rows

    def stock(self):
        address, key, raw = self.words('menu_node', 3)
        return self.camera.word(address + 24) if address else 0, key & 0xffff, raw

    def press(self, key, after=25_000_000):
        self.camera.press(key, after=after)

    def select(self, raw):
        for _ in range(35):
            _, rail, _, current, rows = self.focus()
            assert not rail and raw < rows, self.focus()
            if current == raw:
                return
            down = (raw - current) % rows
            key = 'DOWN' if down <= rows // 2 else 'UP'
            for attempt in range(3):
                try:
                    self.camera.press(key, hold=30_000_000, after=25_000_000,
                                      held_until=lambda: self.focus()[3] != current)
                    break
                except TimeoutError:
                    # The physical release still happened. Let the input and
                    # frame queues settle before trying another press.
                    self.camera.run(120_000_000)
                    if self.focus()[3] != current:
                        break
                    if attempt == 2:
                        pytest.fail(f'{key} toward raw row {raw} stalled at '
                                    f'Focal {self.focus()} and stock {self.stock()}')
        pytest.fail(f'Cannot select raw row {raw} from {self.focus()}')

    def goto_tab(self, tab):
        if self.focus()[0] != tab:
            self.press('LEFT')
            assert self.focus()[1], self.focus()
            for _ in range(7):
                if self.focus()[0] == tab:
                    break
                self.press('DOWN')
            assert self.focus()[0] == tab, self.focus()
        if self.focus()[1]:
            self.press('RIGHT', after=120_000_000)

    def until(self, predicate):
        for _ in range(160):
            if predicate():
                return
            self.camera.run(5_000_000)
        pytest.fail(f'Handoff stalled at Focal {self.focus()} and stock {self.stock()}')


@pytest.fixture(scope='module')
def rec_checkpoint(tmp_path_factory):
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition
    from tools.sd_boot.xpp_mods import compose_card, load_target

    build = modtest.shared('xt20-211-tests')
    manifest = json.loads((build / 'manifest.json').read_text())
    symbols = {name: int(value, 0) for name, value in load_target('xt20-211')['symbols'].items()}
    symbols.update({name: int(value, 0) for name, value in manifest['symbols'].items()})
    sd_card = tmp_path_factory.mktemp('handoffs') / 'sd-card'
    compose_card('xt20-211', build, sd_card)
    definition, assets, options = card_definition(
        resolve_boot('xt20-211'), (sd_card / 'ffboot.bin').read_bytes(),
        storage_profile='profile', camera_settings={'setup': 'done', 'language': 'en'},
        card_files=STOCK_TABS)
    helper = registry.ROOT / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py'
    spec = importlib.util.spec_from_file_location('handoffs_xt20_camera', helper)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    entry = registry.load('xt20-211')
    facts = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts']
    fixture_path = os.environ.get('FOCAL_XPP_CONFIRMATION_FIXTURE')
    capture = None
    if fixture_path:
        from tools.focalized_ui.xpp_capture import XppCapture
        capture = XppCapture(build / 'mods.elf', page_id=0x9e1006)
    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        camera = module.Camera(board, facts, options['xpp_adc']['samples'])
        with capture.observe(board) if capture else nullcontext():
            camera.focus_manual()
            camera.run(350_000_000)
            camera.press('EXE_M', after=340_000_000)
        yield Menu(camera, symbols, capture), board.checkpoint(), camera.frame


def restore(checkpoint):
    menu, saved, frame = checkpoint
    menu.camera.board.restore_checkpoint(saved)
    menu.camera.frame = frame
    return menu


@pytest.fixture
def menu(rec_checkpoint):
    return restore(rec_checkpoint)


@pytest.mark.parametrize('tab, path, landed', [
    pytest.param(tab, path, landed, id='-'.join(f'{raw}:{table}' for raw, table in path))
    for tab, path, landed in HANDOFF_ROUTES
])
def test_native_handoff(menu, tab, path, landed, monkeypatch):
    if landed == 322 and 'Focalized_myMenuConfigure' in menu.symbols:
        pytest.skip('Focal MY MENU owns settings in named-document builds')
    _, child = path[-1]
    capture = menu.capture if child == 318 else None
    board = menu.camera.board
    with capture.observe(board) if capture else nullcontext():
        select_handoff(menu, tab, path)
        before = menu.words('FM_XppFocal_tapProbe', 6)
        skips = menu.words('FM_XppFocal_arrivalSceneSkips', 1)[0]
        menu.press('EXE_M', after=35_000_000)
        menu.until(lambda: menu.words('FM_XppFocal_tapProbe', 6)[1] > before[1])
    stock = menu.stock()
    assert stock[0] == landed, stock
    assert stock[:3] != (241, 241, 0) or child == 318, stock
    if landed == (path[-2][1] if len(path) > 1 else 46 + tab):
        assert stock[2] == path[-1][0]
        assert menu.words('FM_XppFocal_probe', PROBE_CONFIRMS + 1)[PROBE_CONFIRMS] == 1
    if child in (204, 228):  # AF-C CUSTOM SETTINGS, FLASH FUNCTION SETTING
        opens_without_showing_the_stock_menu_it_leaves(menu, skips)
    if child == 318:  # FORMAT
        cancel_format_without_exposing_stock(menu, monkeypatch)


def opens_without_showing_the_stock_menu_it_leaves(menu, skips):
    """Focal's last frame stays up until stock draws the screen the row opens."""
    camera = menu.camera
    shown = [camera.frame[1:]]
    for _ in range(600):
        camera.run(1_000_000)
        if camera.frame[1:] != shown[-1]:
            shown.append(camera.frame[1:])
    assert menu.words('FM_XppFocal_arrivalSceneSkips', 1)[0] > skips
    # One change: from Focal's page straight to the finished stock screen.
    assert len(shown) == 2, len(shown)


def cancel_format_without_exposing_stock(menu, monkeypatch):
    camera = menu.camera
    run = camera.run

    def rgb_at(x, y):
        _, width, _, bgra = camera.frame
        offset = 4 * (y * width + x)
        blue, green, red = bgra[offset:offset + 3]
        return red, green, blue

    def confirmation_open():
        return menu.words('FM_XppFocal_probe', PROBE_CONFIRM_OPEN + 1)[PROBE_CONFIRM_OPEN]

    menu.until(lambda: confirmation_open() and rgb_at(125, 90) == (255, 0, 0))
    if menu.capture:
        menu.until(lambda: menu.capture.glyphs_ready(camera.board))
        menu.capture.write_confirmation(camera.board, Path(os.environ['FOCAL_XPP_CONFIRMATION_FIXTURE']),
                                        size=(720, 480), disclosure=0xfed91bd8, confirmation_row=0x1901)

    def watch_lcd(instructions):
        for _ in range(instructions // 1_000_000):
            run(1_000_000)
            assert not menu.words('FM_XppFocal_probe', PROBE_HIDDEN + 1)[PROBE_HIDDEN]
            # The stock FORMAT frame has an orange border at this point
            # above Focal's dialog. Sample across the entire BACK handoff.
            assert rgb_at(75, 60) != (225, 130, 20)

    with monkeypatch.context() as patch:
        patch.setattr(camera, 'run', watch_lcd)
        menu.press('DISP_B')
        menu.until(lambda: not confirmation_open() and rgb_at(125, 90) != (255, 0, 0))
        camera.run(80_000_000)
    assert menu.stock()[:3] == (241, 241, 0)
    assert menu.focus()[3] == 0


def open_sections(menu, sections):
    for raw, child in sections:
        menu.select(raw)
        menu.press('EXE_M')
        assert menu.focus()[2] == child, menu.focus()


def select_handoff(menu, tab, path):
    menu.goto_tab(tab)
    open_sections(menu, path[:-1])
    menu.select(path[-1][0])


def test_right_hands_off_to_quick_menu_editor(menu):
    select_handoff(menu, 5, ((3, 244), (0, 347)))
    menu.press('RIGHT', after=65_000_000)
    menu.until(lambda: menu.stock()[0] == 347)
    assert menu.words('FM_XppFocal_probe', PROBE_CONFIRMS + 1)[PROBE_CONFIRMS] == 0


@pytest.mark.parametrize('path, parent', [
    pytest.param((*COPYRIGHT_PATH, (0, 466)), 363, id='display-copyright'),
    pytest.param(((6, 247), (0, 364), (2, 472), (0, 558)), 472, id='no-registered-pc'),
])
def test_native_action_refuses_when_stock_marks_it_unavailable(menu, path, parent):
    select_handoff(menu, 5, path)
    before = menu.words('FM_XppFocal_tapProbe', 6)
    menu.press('EXE_M', after=100_000_000)
    menu.until(lambda: menu.words('FM_XppFocal_tapProbe', 6)[2] > before[2])
    assert menu.stock() == (parent, parent, 1)
    assert menu.focus()[2:4] == (parent, 0)
    assert menu.words('FM_XppFocal_probe', PROBE_HIDDEN + 1)[PROBE_HIDDEN] == 0


def test_delete_copyright_is_skipped_without_saved_copyright(menu):
    menu.goto_tab(5)
    open_sections(menu, COPYRIGHT_PATH)
    visited = set()
    for _ in range(4):
        _, _, child, raw, rows = menu.focus()
        assert (child, rows) == (363, 4)
        visited.add(raw)
        menu.camera.press('DOWN', hold=30_000_000, after=25_000_000,
                          held_until=lambda: menu.focus()[3] != raw)
    assert visited == {0, 1, 2}


def test_queued_ok_refuses_when_native_reset_cursor_changes(menu):
    menu.goto_tab(5)
    open_sections(menu, ((0, 241), (7, 325)))
    menu.press('EXE_M', after=80_000_000)
    menu.until(lambda: menu.stock() == (325, 325, 0))
    menu.press('DISP_B', after=80_000_000)
    menu.until(lambda: menu.words('FM_XppFocal_probe', PROBE_HIDDEN + 1)[PROBE_HIDDEN] == 0)
    assert menu.focus()[2:4] == (325, 0)
    before = menu.words('FM_XppFocal_tapProbe', 6)
    confirms = menu.words('FM_XppFocal_probe', PROBE_CONFIRMS + 1)[PROBE_CONFIRMS]
    injected = menu.words('xpp_menu_injected_keys', 1)

    def alter_cursor_after_queue():
        if menu.words('FM_XppFocal_tapProbe', 6)[4] == before[4]:
            return False
        # Simulate a native cursor change after Focal queued the final OK
        # while the physical key still holds the queue. Stock must not see OK.
        assert menu.stock() == (325, 325, 0)
        menu.camera.board.write_physical(menu.symbols['menu_node'] + 8, struct.pack('<I', 1))
        return True

    menu.camera.press('EXE_M', hold=30_000_000, after=45_000_000,
                      held_until=alter_cursor_after_queue)
    menu.until(lambda: menu.words('FM_XppFocal_tapProbe', 6)[2] > before[2])
    assert menu.stock() == (325, 325, 1)
    assert menu.focus()[2:4] == (325, 0)
    assert menu.words('FM_XppFocal_probe', PROBE_HIDDEN + 1)[PROBE_HIDDEN] == 0
    assert menu.words('FM_XppFocal_probe', PROBE_CONFIRMS + 1)[PROBE_CONFIRMS] == confirms
    assert menu.words('xpp_menu_injected_keys', 1) == injected
