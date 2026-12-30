"""Focal owns Q on the X-T20: the page runs stock's Q transaction itself.

Q in shooting mode opens the page without stock's Q screen beneath it: the
shooting screen's own state machine never leaves its idle state. D-pad, dials,
OK, BACK, the shutter and held Q are answered by the page through stock's menu
controller and apply path. A held Q opens EDIT/SAVE QUICK MENU the same way,
without stock's editor screen. When the page cannot open, stock's Q opens.

The settings a step changes are compared with what stock's own Q writes for the
same input (measured on a card without the session). Emulator evidence only.
"""
import json

import pytest

from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera
from decomp.mods.focalized_ui.tests.xt20_prebuilt import prebuilt_xt20_image
from emulator.boards.boot_profile import resolve_boot
from emulator.viewer.xpp.inputs import XppAdcInputs
from fujimod.emulator.board import make_board
from tools import firmware_registry as registry
from tools.bringup.reference_inputs import _catalog_controls
from tools.emulator.prepare.xpp import card_definition
from tools.sd_boot import xpp_mods
from tools import stock_facts

pytestmark = [pytest.mark.slow, pytest.mark.timeout(900),
              pytest.mark.focalized_ui_cpu_seconds(600)]
POLL_COUNTER = 0xfdb034          # as in xt20_camera: the key poll the board does not start itself
SCREEN_STATES = 0x8c             # from ui_screen_step: the REC and the menu state machine's states
SHOOTING, STOCK_Q = (4, 0), (28, 23)
REC = 3                          # ui_mode; stock's own editor runs in 5
Q_TABLE, EDITOR_TABLE, CHOICES_TABLE = 2, 347, 460   # menu_node keys
BANK0 = 0x114c36c                # settings bank 0 (xt20_camera.BANKS)
ISO, DYNAMIC_RANGE = 0x151, 0x12d
Q_POSITION = 0x24e               # property 0x3c0
Q_SLOTS = 0xd6                   # the function of each Q slot


class QCamera:
    def __init__(self, camera, inputs):
        self.camera, self.board, self.inputs = camera, camera.board, inputs
        self.symbols = camera.symbols
        self.rest_levels = list(inputs.levels)

    def restore(self, saved):
        """The board as saved, and the dials and lever where the board has them."""
        self.board.restore_checkpoint(saved)
        self.inputs.levels[:] = self.rest_levels

    def number(self, address, size=4):
        return int.from_bytes(bytes(self.board.read_physical(address, size)), 'little')

    def symbol(self, name, size=4):
        return self.number(self.symbols[name], size)

    def setting(self, offset):
        return self.number(BANK0 + offset, 1)

    @property
    def screens(self):
        base = self.symbols['ui_screen_step'] + SCREEN_STATES
        return self.number(base, 2), self.number(base + 2, 2)

    @property
    def table(self):
        return self.number(self.symbols['menu_node'] + 4, 2)

    @property
    def tile(self):
        return self.number(self.symbols['menu_node'] + 8)

    def assert_page(self, tile=None):
        assert self.symbol('xpp_focal_open') and self.symbol('xpp_focal_q_mode')
        assert self.symbol('menu_open', 1) == 1 and self.table == Q_TABLE
        assert self.symbol('ui_mode', 1) == REC
        assert self.screens == SHOOTING, "stock's Q screen opened under the page"
        if tile is not None:
            assert self.tile == tile

    def assert_shooting(self):
        assert not self.symbol('xpp_focal_open') and not self.symbol('menu_open', 1)
        assert self.symbol('ui_mode', 1) == REC and self.screens == SHOOTING

    def assert_editor(self, slot=None, choices=False):
        assert self.symbol('xpp_focal_open') and self.symbol('xpp_focal_qedit_mode')
        assert self.symbol('menu_open', 1) == 1
        assert self.table == (CHOICES_TABLE if choices else EDITOR_TABLE)
        assert self.symbol('ui_mode', 1) == REC, "stock's editor opened under the page"
        assert self.screens == SHOOTING, "stock's Q screen opened under the page"
        if slot is not None:
            assert self.tile == slot

    def press(self, key, after=350_000_000):
        self.camera.press(key, after=after)

    def dial(self, name, step):
        self.inputs.turn_dial(name + '_command_dial', step)
        self.camera.run(300_000_000)

    def hold_q(self):
        self.inputs.press('quick_menu_button')
        self.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
        self.camera.run(700_000_000)
        self.inputs.release()
        self.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
        self.camera.run(300_000_000)

    def set_control(self, name, position):
        behavior = self.inputs.controls[name]['behavior']
        positions = behavior.get('positions') or behavior['motion']['positions']
        self.inputs.set_position(name, next(row['id'] for row in positions
                                            if position in row['id'].upper()))
        self.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
        self.camera.run(900_000_000)

    def half_press(self, down):
        self.board.native.xpp_gpio_input('gpio', 0, 0, not down)
        self.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
        self.camera.run(400_000_000)


@pytest.fixture(scope='module')
def shooting(tmp_path_factory):
    build = prebuilt_xt20_image()
    manifest = json.loads((build / 'manifest.json').read_text())
    target = xpp_mods.load_target('xt20-211')
    symbols = {name: int(value, 0) for name, value in
               (target['symbols'] | manifest['symbols']).items()}
    sd_card = tmp_path_factory.mktemp('q-session') / 'sd-card'
    xpp_mods.compose_card('xt20-211', build, sd_card)
    definition, assets, options = card_definition(
        resolve_boot('xt20-211'), (sd_card / 'ffboot.bin').read_bytes(), storage_profile='profile',
        camera_settings={'setup': 'done', 'language': 'en'})
    entry = registry.load('xt20-211')
    facts = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts']
    selected = _catalog_controls(entry, root=registry.ROOT)
    with make_board(definition, assets) as board:
        board.set_execution_policy('exact')
        camera = Camera(board, facts, options['xpp_adc']['samples'])
        camera.symbols = symbols
        inputs = XppAdcInputs(board, selected['physical_controls'], selected['control_ids'],
                              facts['cfgdata_location'], list(options['xpp_adc']['samples']),
                              firmware_id='xt20-211', body_id=selected['body']['id'],
                              connections=selected['body']['connections'])
        camera.focus_manual()
        camera.run(350_000_000)
        q = QCamera(camera, inputs)
        q.assert_shooting()
        live = board.checkpoint()
        q.press('K_Q', after=500_000_000)
        q.assert_page(0)
        yield q, live, board.checkpoint()


@pytest.fixture
def live(shooting):
    q, saved, _ = shooting
    q.restore(saved)
    return q


@pytest.fixture
def page(shooting):
    q, _, saved = shooting
    q.restore(saved)
    return q


def test_steps_apply_as_stock_q_does_and_back_keeps_them(page):
    page.press('RIGHT')
    page.assert_page(1)
    assert page.setting(ISO) == 0xc
    page.dial('rear', 1)
    assert page.setting(ISO) == 0xb
    page.press('RIGHT')
    page.dial('front', 1)
    assert page.setting(DYNAMIC_RANGE) == 0
    page.assert_page(2)
    page.press('DISP_B')
    page.assert_shooting()
    assert (page.setting(ISO), page.setting(DYNAMIC_RANGE)) == (0xb, 0)
    assert page.setting(Q_POSITION) == 2, 'the focus is saved on close'


@pytest.mark.parametrize('key', ['EXE_M', 'K_Q'])
def test_ok_and_q_close_and_q_reopens_on_the_last_tile(page, key):
    page.press('DOWN')
    page.assert_page(4)
    page.press(key)
    page.assert_shooting()
    page.press('K_Q', after=500_000_000)
    page.assert_page(4)


def test_half_press_closes_q_keeps_the_values_and_reaches_stock(page):
    page.press('RIGHT')
    page.dial('rear', 1)
    page.half_press(True)
    assert not page.symbol('xpp_focal_open') and not page.symbol('menu_open', 1)
    assert page.screens != SHOOTING, 'stock did not see the half-press'
    page.half_press(False)
    page.assert_shooting()
    assert page.setting(ISO) == 0xb


def test_detents_during_a_running_apply_are_all_taken(page):
    # Stock's executor refuses a command while the last setting is applied;
    # the page keeps the step and runs it next.
    page.press('RIGHT')
    page.dial('rear', 2)
    assert page.setting(ISO) == 1, '0xc, 0xb, 1 are the ISO steps down'


@pytest.mark.parametrize('leave', ['shutter', 'play', 'back'])
def test_leaving_right_behind_a_step_still_closes_the_transaction(page, leave):
    page.press('RIGHT')
    page.inputs.turn_dial('rear_command_dial', 1)
    page.camera.run(10_000_000)
    if leave == 'shutter':
        page.half_press(True)
        page.half_press(False)
    else:
        page.press({'play': 'K_PLAY', 'back': 'DISP_B'}[leave], after=900_000_000)
    assert not page.symbol('menu_open', 1), "the Q transaction stayed open under stock's screen"
    assert not page.symbol('xpp_focal_open')
    assert page.setting(ISO) == 0xb
    if leave == 'play':
        assert page.symbol('ui_mode', 1) == 4
    else:
        page.assert_shooting()


def test_a_close_stock_refuses_still_leaves_no_transaction(page):
    """Stock's executor returns before its controller when its dispatcher is
    busy. Seen on the camera (2026-12-28): the page was gone, the transaction
    stayed open, and the next Q was stock's."""
    page.press('RIGHT')
    site = page.symbols['menu_issue_setparam'] + 0x14     # bne to its return, after the dispatcher
    word = bytes(page.board.read_physical(site, 4))
    assert word == bytes.fromhex('5e00001a')
    page.board.write_physical(site, word[:3] + b'\xea')   # b: always refused
    try:
        page.press('DISP_B', after=300_000_000)
    finally:
        page.board.write_physical(site, word)
    page.assert_shooting()
    page.press('K_Q', after=700_000_000)
    page.assert_page()


def test_held_q_on_the_page_opens_the_editor_and_returns(page):
    page.press('RIGHT')
    page.hold_q()
    page.assert_editor()
    page.press('DISP_B', after=700_000_000)
    page.assert_page(1)
    page.press('RIGHT')
    page.assert_page(2)


def test_half_press_in_the_editor_does_not_return_to_q(page):
    page.hold_q()
    page.assert_editor()
    page.half_press(True)
    page.half_press(False)
    page.assert_shooting()


def test_held_q_from_live_view_opens_the_editor_and_returns_there(live):
    live.hold_q()
    live.assert_editor()
    live.press('DISP_B', after=700_000_000)
    live.assert_shooting()


def test_editor_list_ok_keeps_the_function_and_back_puts_the_old_one_back(live):
    slot = Q_SLOTS + 4
    live.hold_q()
    live.press('DOWN')
    live.assert_editor(4)
    before = live.setting(slot)
    live.press('EXE_M')
    live.assert_editor(choices=True)
    live.press('DOWN')
    assert live.setting(slot) != before, 'a list move applies the function, as stock does'
    live.press('DISP_B')
    live.assert_editor(4)
    assert live.setting(slot) == before
    live.press('EXE_M')
    live.press('DOWN')
    live.press('EXE_M')
    live.assert_editor(4)
    kept = live.setting(slot)
    assert kept != before
    live.press('DISP_B', after=700_000_000)
    live.assert_shooting()
    assert live.setting(slot) == kept


def test_shutter_and_play_in_the_editor_list_keep_the_function_as_stock_does(live):
    saved = live.board.checkpoint()
    for leave in 'shutter', 'play':
        live.restore(saved)
        live.hold_q()
        live.press('EXE_M')
        live.press('DOWN')
        live.assert_editor(choices=True)
        moved = live.setting(Q_SLOTS)
        if leave == 'shutter':
            live.half_press(True)
            live.half_press(False)
            live.assert_shooting()
        else:
            live.press('K_PLAY', after=900_000_000)
            assert live.symbol('ui_mode', 1) == 4 and not live.symbol('menu_open', 1)
        assert live.setting(Q_SLOTS) == moved


@pytest.mark.parametrize('control, position', [('drive_dial', 'MOV'),
                                               ('auto_mode_selector_lever', 'AUT')])
def test_mode_controls_in_the_editor_list_discard_an_unconfirmed_function(live, control, position):
    saved = live.board.checkpoint()
    for confirmed in False, True:
        live.restore(saved)
        before = live.setting(Q_SLOTS)
        live.hold_q()
        live.press('EXE_M')
        live.press('DOWN')
        live.assert_editor(choices=True)
        moved = live.setting(Q_SLOTS)
        assert moved != before
        if confirmed:
            live.press('EXE_M')
            live.assert_editor()
        live.set_control(control, position)
        assert not live.symbol('xpp_focal_open') and not live.symbol('menu_open', 1)
        assert live.setting(Q_SLOTS) == (moved if confirmed else before)


def test_the_tone_curve_tile_keeps_its_own_dials(page):
    if 'FM_ToneCurve_quick' not in page.symbols:
        pytest.skip('no tone-curve tile on this card')
    page.press('DOWN')
    page.press('DOWN')
    page.assert_page(8)
    highlight = page.setting(0x131)
    shadow = page.setting(0x132)
    # Right lowers the value, as on stock's own tone tiles (the settings count down from +4).
    whole = 2 if 'tone_steps_xpp_select' in page.symbols else 1     # tone-steps: a detent is half a step
    page.dial('front', whole)
    assert (page.setting(0x131), page.setting(0x132)) == (highlight + 1, shadow)
    page.dial('rear', -whole)
    assert (page.setting(0x131), page.setting(0x132)) == (highlight + 1, shadow - 1)
    page.assert_page(8)


def test_stock_q_opens_when_the_page_failed(live):
    error = live.symbols['FM_XppFocal_probe'] + 16
    live.board.write_physical(error, (5).to_bytes(4, 'little'))
    live.press('K_Q', after=600_000_000)
    assert live.symbol('menu_open', 1) == 1 and live.screens == STOCK_Q
    live.press('DISP_B', after=500_000_000)
    live.board.write_physical(error, bytes(4))
    live.assert_shooting()
    live.press('K_Q', after=500_000_000)
    live.assert_page()
