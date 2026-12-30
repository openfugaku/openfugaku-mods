"""Drives BUTTON/DIAL SETTING > DIAL SETTING on the X-T20 graph board: the
page by its keys, the physical dials by their scanner inputs."""
import collections
import json
import shutil
import struct
from pathlib import Path

from tools import firmware_registry as registry
from tools.bringup.control_mod import documents
from tools.sd_boot import xpp_mods

from decomp.mods.controls.tests import xpp_binding_native as controls
from decomp.mods.focalized_ui.tests.test_xt20_setup_handoffs_native import PROBE_CONFIRM_OPEN, Menu
from tools import stock_facts

MODS = registry.ROOT / 'decomp/mods'

EXPOSURE, SHUTTER, DRIVE, COMMAND, AUTO, FOCUS = range(6)
OVERVIEW, EDITOR, SLOTS = range(3)
FIELDS = ('exposure_compensation_dial', 'shutter_speed_dial', 'drive_dial', None,
          'auto_mode_selector_lever', 'focus_mode_selector')
CONTROL_IDS = (3, 9, 8, None, 10, 11)


class DialPage(Menu):
    """A booted camera with the page's keys and its state."""

    def __init__(self, image, directory, files=None, recipes=()):
        shutil.rmtree(directory, ignore_errors=True)
        xpp_mods.compose_card('xt20-211', image, directory)
        manifest = json.loads((image / 'manifest.json').read_text())
        symbols = {name: int(value, 0) for name, value in
                   (xpp_mods.load_target('xt20-211')['symbols'] | manifest['symbols']).items()}
        self.board, options = controls.helpers.boot_seeded(
            (directory / 'ffboot.bin').read_bytes(), ({controls.SETTINGS: files} if files else {}) | {
                f'FUJIMOD/RECIPES/R{index}.JSN': json.dumps({'name': name}).encode()
                for index, name in enumerate(recipes)})
        facts = json.loads(stock_facts.firmware_file(registry.load('xt20-211'), 'facts.json').read_text())['facts']
        super().__init__(controls.helpers.Camera(self.board, facts, options['xpp_adc']['samples']), symbols)
        self.camera.stock = symbols
        self.inputs = {row['id']: row for row in documents('xt20-211')[1]['inputs']}
        self.by_event = {row['event']: row for row in self.inputs.values()
                         if row.get('scanner') and type(row.get('event')) is int}
        self.camera.run(350_000_000)

    def state(self):
        raw = bytes(self.board.read_physical(self.symbols['Focalized_dialSetting'], 14))
        names = ('open', 'screen', 'row', 'place', 'position', 'focus', 'slot', 'sheet', 'choices', 'choice')
        return dict(zip(('passes', *names), struct.unpack('<I10B', raw)))

    def wait(self, budget=800, **wanted):
        for _ in range(budget // 5):
            state = self.state()
            if all(state[name] == value for name, value in wanted.items()):
                return state
            self.camera.run(5_000_000)
        raise AssertionError(('page did not reach', wanted, self.state(), self.failures()))

    def failures(self):
        # The probe's failure field follows confirm_open (focalized-ui/xpp/root.c).
        return {'runtime': self.words('FM_XppFocal_probe', PROBE_CONFIRM_OPEN + 2)[-1],
                'layout': self.words('FM_FocalHost_layoutFailures', 1)[0]}

    def key(self, name, **wanted):
        self.camera.press(name, hold=20_000_000, after=20_000_000)
        return self.wait(**wanted) if wanted else self.state()

    def open(self):
        self.press('EXE_M', after=340_000_000)
        self.goto_tab(5)
        self.select(3)
        self.press('EXE_M', after=80_000_000)
        self.select(2)     # DIAL SETTING, below FUNCTION (Fn) SETTING
        self.press('EXE_M', after=60_000_000)
        return self.wait(open=1, screen=OVERVIEW)

    def close(self):
        for _ in range(8):
            if self.board.read_physical(self.symbols['menu_open'], 1) == b'\0':
                break
            self.press('DISP_B', after=80_000_000)
        else:
            raise AssertionError(('menu stayed open', self.focus()))
        assert not any(self.failures().values()), self.failures()
        self.camera.run(300_000_000)

    def row(self, row):
        while (now := self.state()['row']) != row:
            self.key('DOWN' if now < row else 'UP', row=now + (1 if now < row else -1))

    def edit(self, row):
        self.row(row)
        return self.key('EXE_M', screen=EDITOR)

    def choose(self, index):
        """Open the sheet and take its choice at `index`; the page is back after it."""
        self.key('EXE_M', sheet=1)
        while (now := self.state()['choice']) != index:
            self.key('DOWN' if now < index else 'UP', choice=now + (1 if now < index else -1))
        self.key('EXE_M', sheet=0)

    def position(self, position):
        while (now := self.state()['position']) != position:
            self.key('RIGHT' if now < position else 'LEFT', position=now + (1 if now < position else -1))

    def step_value(self, key):
        passes = self.state()['passes']
        self.camera.press(key, hold=20_000_000, after=20_000_000)
        for _ in range(80):
            if self.state()['passes'] != passes:
                return
            self.camera.run(5_000_000)
        raise AssertionError((key, 'changed nothing', self.state()))

    def assigned(self, row, action, budget=600):
        """Wait until the control's live assignment is `action` (0 is STOCK)."""
        for _ in range(budget // 5):
            if self.words('fujimod_bindings', 12)[CONTROL_IDS[row]] == action:
                return
            self.camera.run(5_000_000)
        raise AssertionError((row, 'assigned', self.words('fujimod_bindings', 12), 'wanted', action))

    def saved(self, predicate=lambda dial: True):
        """controls.dial on the card once `predicate` holds for it."""
        dial = None
        for _ in range(60):
            document = controls.card_settings(self.camera)
            dial = json.loads(document).get('controls', {}).get('dial') if document else None
            if dial and predicate(collections.defaultdict(dict, dial)):
                return collections.defaultdict(dict, dial)
            self.camera.run(20_000_000)
        raise AssertionError(('settings not saved', dial))

    def turn(self, event):
        """Stand a dial at the position with this scanner event."""
        witness = self.by_event[event]['scanner']['witness']
        self.board.native.xpp_adc_input(
            'adc', witness['source'], (self.camera.cfg(witness['upper']) + self.camera.cfg(witness['lower'])) // 2)
        self.board.write_physical(controls.helpers.POLL_COUNTER, (8).to_bytes(4, 'little'))

    def lever(self, key):
        """The focus mode selector's GPIO inputs."""
        for pin, level in zip((9, 10), controls.FOCUS_LEVELS[key]):
            self.board.native.xpp_gpio_input('gpio', 10, pin, level)
        self.board.write_physical(controls.helpers.POLL_COUNTER, (8).to_bytes(4, 'little'))

    def sampled(self, name, index=0):
        return self.camera.word(self.symbols[name] + 4 * index)

    def until_sampled(self, wanted, name, index=0, budget=1500):
        for _ in range(budget // 10):
            if self.sampled(name, index) == wanted:
                return
            self.camera.run(10_000_000)
        raise AssertionError((name, index, 'is', self.sampled(name, index), 'wanted', wanted))
