"""The X-T20 Focal sliders keep every value, not only the first (SCREEN SET-UP).

Owner (cap11ft/cap11fu, cap11ga): "the first slider OK keeps its value, later
OKs on any slider (also the first again) return to the menu without keeping the
value." The X-T20 page applied values by recording stock's UI_EXE_SETPARAM and
running stock's menu dispatcher (`menu_setparam` then `menu_exe_dispatch`),
whose state machine stops handling the command after the first apply (dispatch
returns 0, the property stays). Focal now applies through stock's setter and
the commit steps the dispatcher runs (`setp_apply_row`, `ui_exe_record(0)`,
`ui_setp_publish_after_apply`), with no dependence on stock's menu state.

Emulator evidence only. LCD BRIGHTNESS (property 63) and LCD COLOR (68) are the
SCREEN SET-UP scales; each is opened twice with two different values. Both are
the shared slider's rows: the model's axis probe mirrors the open page (its
index is the stock row the step shows, highest value first).

Every step, OK and BACK must also reach the LCD: stock's setter only stores
these values in the SET-UP modes, so Focal sends the display request itself.
"""
from contextlib import contextmanager
import json
import struct
import tempfile
from pathlib import Path

from PIL import Image
import pytest

from decomp.mods.focalized_ui.tests.xt20_image_request import image_request
from decomp.tools import mod_ninja_xpp
from tools import firmware_registry as registry
from tools import stock_facts

MOD = registry.ROOT / 'decomp/mods/focalized-ui'
BUILD = image_request(MOD)
pytestmark = [pytest.mark.ninja_build(BUILD), pytest.mark.slow,
              pytest.mark.focalized_ui_cpu_seconds(1800), pytest.mark.timeout(3000)]

WIDTH, HEIGHT = 720, 480
LCD_LAG = 320_000_000
SETUP_SHOW = 0xeb1c10        # UIMENUCOM_SETUP_SHOW_TBL, the SCREEN SET-UP section
ROW_END = 0x7ffffffe
LCD_BRIGHTNESS = 63          # SCREEN SET-UP row 2, eleven values
OUTPUT_LCD = 0xd1            # stock's display id in the requests
LCD_COLOR = 68               # SCREEN SET-UP row 3, eleven values
# The running settings bank and the property's byte in it: backup_get's handlers
# for 63 and 68 read bank base 0x114c36c + bank * 0x1728, bytes +0x89 and +0x8d.
BANK_BASE = 0x114c36c
BANK_STRIDE = 0x1728
BANK_BYTE = {LCD_BRIGHTNESS: 0x89, LCD_COLOR: 0x8d}
STATE_FIELDS = ('tab row top rail rows page pages child_key child_kind raw_row raw_rows '
                'option_key option_rows option_row option_serial').split()
PROBE_FIELDS = (
    'registered opens closes active error focused key_events last_key last_phase last_mode '
    'last_press_serial last_press_key last_press_phase last_release_serial last_release_key '
    'last_release_phase control_events last_control_serial last_control_key last_control_phase '
    'last_control_consumed last_control_press_serial last_control_press_key '
    'last_control_press_phase last_control_press_consumed last_control_release_serial '
    'last_control_release_key last_control_release_phase last_control_release_consumed '
    'closed_consumed sound_returns step_open root_steps language_id key_results last_consumed '
    'quick_menu_consumed capture_passes playback_passes stock_opened stock_closed_first '
    'stock_screens hidden syncs sync_key sync_row sync_tab closed_dip_ms passes '
    'pass_gap_last pass_gap_max pass_gap_sum wakes wake_delay_last wake_delay_max '
    'offscreen_keys confirms'
).split()
APPLY_FIELDS = ('property key before after deps menu_open ui_mode node_key node_row '
                'applied attempts').split()


@pytest.fixture(scope='module')
def card(tmp_path_factory):
    """The composed full-image card of the Focal build (one build for the module)."""
    from tools.sd_boot.xpp_mods import compose_card
    build = mod_ninja_xpp.build(BUILD)
    output = Path(tempfile.mkdtemp(prefix='slider-apply-',
                                   dir=_out_root()))
    compose_card('xt20-211', build, output / 'sd-card')
    manifest = json.loads((build / 'manifest.json').read_text())
    return dict(directory=output, ffboot=(output / 'sd-card/ffboot.bin').read_bytes(),
                manifest=manifest)


def _out_root():
    root = registry.ROOT / 'out/focal-backend/xt20-slider-apply'
    root.mkdir(parents=True, exist_ok=True)
    return root


class Sliders:
    """One booted X-T20 with the Focal page open on SETUP_REC's SCREEN SET-UP."""

    def __init__(self, card, out):
        from emulator.boards.boot_profile import resolve_boot
        from emulator.viewer.xpp.inputs import XppAdcInputs
        from fujimod.emulator.board import make_board
        from tools.bringup.reference_inputs import _catalog_controls
        from tools.emulator.prepare.xpp import card_definition
        from tools.sd_boot.xpp_mods import load_target
        import importlib.util

        self.out = Path(out)
        self.out.mkdir(parents=True, exist_ok=True)
        self.symbols = {name: int(value, 0) for name, value in card['manifest']['symbols'].items()}
        entry = registry.load('xt20-211')
        self.facts = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts']
        target = load_target('xt20-211')
        self.target_symbols = {name: int(value, 0) for name, value in target['symbols'].items()}
        definition, assets, options = card_definition(
            resolve_boot('xt20-211'), card['ffboot'], storage_profile='profile',
            camera_settings={'setup': 'done', 'language': 'en'})
        self.board = make_board(definition, assets)
        self.board.__enter__()
        self.board.set_execution_policy('exact')
        helper_path = registry.ROOT / 'decomp/mods/lib/menu/xpp/tests/xt20_camera.py'
        spec = importlib.util.spec_from_file_location('slider_apply_camera', helper_path)
        helper = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(helper)
        self.camera = helper.Camera(self.board, self.facts, options['xpp_adc']['samples'])
        selected = _catalog_controls(entry, root=registry.ROOT)
        self.inputs = XppAdcInputs(
            self.board, selected['physical_controls'], selected['control_ids'],
            self.facts['cfgdata_location'], list(options['xpp_adc']['samples']),
            firmware_id='xt20-211', body_id=selected['body']['id'],
            connections=selected['body']['connections'])
        self.state_address = self.symbols['FM_XppFocal_menuState']
        self.probe_address = self.symbols['FM_XppFocal_probe']
        self.applies_address = self.symbols['FM_XppFocal_applies']
        self.axis_address = self.symbols['FM_XppFocal_axisProbe']
        self.apply_address = self.symbols['FM_XppFocal_applyProbe']
        self.menu_open = self.target_symbols['menu_open']
        self.ui_mode = self.target_symbols['ui_mode']
        self.menu_node = self.target_symbols['menu_node']
        self.settings_canonical = 0x11d5d90     # settings_bank0_serialize_reload's literal
        self.settings_bytes = 0xe74
        self.steps = []
        self.requests = []
        self.watch_requests()

    def close(self):
        try:
            self.board.__exit__(None, None, None)
        except Exception:  # noqa: BLE001
            pass

    # -- reads

    def read(self, address, fields):
        raw = bytes(self.board.read_physical(address, 4 * len(fields)))
        return dict(zip(fields, struct.unpack(f'<{len(fields)}I', raw)))

    def state(self):
        state = self.read(self.state_address, STATE_FIELDS)
        state['mode'] = bytes(self.board.read_physical(self.ui_mode, 1))[0]
        state['menu'] = bytes(self.board.read_physical(self.menu_open, 1))[0]
        state['node'] = struct.unpack('<IH2xI', bytes(self.board.read_physical(
            self.menu_node, 12)))
        return state

    def probe(self):
        return self.read(self.probe_address, PROBE_FIELDS)

    def axis(self):
        return self.read(self.axis_address, ('active', 'count', 'index', 'opens', 'applies'))

    def applies(self):
        return self.read(self.applies_address, ('dispatched', 'direct'))

    def apply_record(self):
        return self.read(self.apply_address, APPLY_FIELDS)

    def header(self, table):
        data = bytes(self.board.read_physical(table, 0x1c))
        return dict(property=struct.unpack_from('<H', data, 2)[0],
                    rows_per_page=struct.unpack_from('<I', data, 4)[0],
                    parent=struct.unpack_from('<I', data, 12)[0],
                    rows=struct.unpack_from('<I', data, 16)[0],
                    resources=struct.unpack_from('<I', data, 20)[0],
                    id=struct.unpack_from('<I', data, 24)[0])

    def table_rows(self, table):
        pointer = self.header(table)['rows']
        rows = []
        if not 0x10000 <= pointer < 0x8000000:
            return rows
        for index in range(128):
            key, child = struct.unpack('<II', bytes(self.board.read_physical(
                pointer + index * 8, 8)))
            if key == ROW_END:
                break
            rows.append((key, child))
        return rows

    def sliders(self, table):
        """Rows of `table` whose child is one of Focal's scale screens."""
        found = []
        for index, (key, child) in enumerate(self.table_rows(table)):
            if not child:
                continue
            head = self.header(child)
            rows = self.table_rows(child)
            if head['rows_per_page'] != 1 or len(rows) < 3:
                continue
            if any(grand for _, grand in rows):
                continue
            found.append(dict(row=index, row_key=key, property=head['property'],
                              values=len(rows), keys=[row_key for row_key, _ in rows]))
        return found

    def watch_requests(self):
        """Record (property, output, level) of stock's display requests while the camera runs."""
        points = {self.target_symbols[name]: prop for name, prop in
                  (('ui_request_display_brightness', LCD_BRIGHTNESS),
                   ('ui_request_display_color', LCD_COLOR))}
        native, run = self.board.native, self.camera.run

        def register(core, index):
            return native.reg_read(core, json.dumps({'Arm32': {'R': index}}))

        @contextmanager
        def watching():
            # Only around an action: a watched run is slow.
            for core in (0, 1):
                native.instruction_points(core, sorted(points))
            self.camera.run = observed
            try:
                yield
            finally:
                self.camera.run = run
                for core in (0, 1):
                    native.instruction_points(core, [])
        self.watching = watching

        def observed(instructions, *args, **kwargs):
            end = self.board.instructions + instructions
            while self.board.instructions < end:
                before = self.board.instructions
                # One board run at a time: another would move on from a stopped core.
                run(1_000_000, *args, **kwargs)
                stopped = False
                while (event := native.instruction_event()) is not None:
                    core, address = event
                    stopped = True
                    self.requests.append((points[address & ~0x40000000],
                                          register(core, 0), register(core, 1)))
                    native.instruction_resume(core, address)
                if not stopped and self.board.instructions == before:
                    break

    def bank_byte(self, prop, bank=0):
        return bytes(self.board.read_physical(BANK_BASE + bank * BANK_STRIDE + BANK_BYTE[prop], 1))[0]

    def visible(self):
        probe = self.probe()
        state = self.state()
        return probe['active'] == 1 and probe['hidden'] == 0 and state['menu'] == 1 \
            and state['mode'] in (3, 5)

    def snap(self, label):
        record = dict(label=label, state=self.state(), axis=self.axis(),
                      applies=self.applies(), apply=self.apply_record())
        self.steps.append(record)
        return record

    # -- driving

    def run(self, instructions):
        self.camera.run(instructions)
        assert self.board.failure is None, self.board.failure

    def press(self, key, after=80_000_000):
        self.camera.press(key, after=after)
        assert self.board.failure is None, self.board.failure

    def dial(self, steps, after=80_000_000):
        # The dial that posts CMD2_L/CMD2_R, which the page takes as UP and DOWN on the rail and the rows alike.
        self.inputs.turn_dial('rear_command_dial', steps)
        self.run(after)

    def shot(self, name):
        self.run(LCD_LAG)
        assert self.camera.frame is not None, 'no modeled LCD frame'
        path = self.out / (name if name.endswith('.png') else name + '.png')
        Image.frombytes('RGBA', (self.camera.frame[1], self.camera.frame[2]),
                        self.camera.frame[3]).save(path)
        return path

    def boot_to_menu(self):
        for _ in range(60):
            if self.state()['mode'] == 3:
                break
            self.run(10_000_000)
        assert self.state()['mode'] == 3, self.snap('boot')
        self.run(350_000_000)
        self.press('EXE_M')
        for _ in range(30):
            if self.probe()['active'] == 1 and self.state()['menu'] == 1:
                break
            self.run(20_000_000)
        assert self.probe()['active'] == 1, self.snap('menu open')
        self.run(LCD_LAG)

    def to_setup_rows(self):
        if not self.state()['rail']:
            self.press('LEFT', after=60_000_000)
        for _ in range(20):
            if self.state()['rail']:
                break
            self.run(20_000_000)
        for _ in range(16):
            state = self.state()
            if state['tab'] == 5:
                break
            self.dial(1 if state['tab'] < 5 else -1)
        assert self.state()['tab'] == 5, self.snap('SET-UP tab')
        if self.state()['rail']:
            self.press('RIGHT', after=60_000_000)
        for _ in range(30):
            if self.visible() and not self.state()['rail']:
                break
            self.run(20_000_000)
        assert self.visible() and not self.state()['rail'], self.snap('SET-UP rows')

    def focus(self, row):
        for _ in range(30):
            state = self.state()
            if state['row'] == row:
                return True
            self.dial(-1 if state['row'] > row else 1)
        return False

    def enter_rows(self):
        for _ in range(5):
            state = self.state()
            if self.visible() and state['tab'] == 5 and not state['child_key'] \
                    and not state['rail']:
                return True
            self.press('DISP_B')
            self.run(60_000_000)
        return False

    def open_slider(self, slot, section_row):
        assert self.enter_rows(), self.snap('rows')
        if not self.state()['child_key']:
            assert self.focus(section_row), self.snap('section focus')
            self.run(60_000_000)
            self.press('EXE_M')
            self.run(120_000_000)
        assert self.state()['child_key'], self.snap('section open')
        assert self.focus(slot['row']), self.snap('row focus')
        self.run(60_000_000)
        self.press('EXE_M')
        self.run(100_000_000)
        return self.snap('slider open')

    def apply(self, slot, section_row, direction, label):
        """Open, move one value, OK, and report the recorded apply and the reopen index."""
        opened = self.open_slider(slot, section_row)
        assert opened['axis']['active'] == 1, opened
        start = opened['axis']['index']
        self.shot(f'{label}-slider-before')
        self.requests.clear()
        with self.watching():
            self.dial(direction, after=100_000_000)
        moved = self.axis()['index']
        assert moved != start, ('slider did not move', start, moved)
        key = slot['keys'][moved]
        assert self.bank_byte(slot['property']) == key
        assert self.requests[-1:] == [(slot['property'], OUTPUT_LCD, key)], self.requests
        self.shot(f'{label}-slider-moved')

        # BACK restores the opening level through the live preview path.
        with self.watching():
            self.press('DISP_B', after=120_000_000)
        assert self.axis()['active'] == 0
        assert self.bank_byte(slot['property']) == slot['keys'][start]
        assert self.requests[-1] == (slot['property'], OUTPUT_LCD, slot['keys'][start]), self.requests
        self.shot(f'{label}-after-cancel')
        assert self.open_slider(slot, section_row)['axis']['index'] == start
        self.dial(direction, after=100_000_000)
        assert self.axis()['index'] == moved
        self.requests.clear()
        with self.watching():
            self.press('EXE_M')
            self.run(150_000_000)
        self.shot(f'{label}-after-ok')
        assert self.requests[-1] == (slot['property'], OUTPUT_LCD, key), self.requests
        record = self.apply_record()
        after = self.axis()
        assert after['active'] == 0, after
        reopened = self.open_slider(slot, section_row)
        assert reopened['axis']['active'] == 1, reopened
        index = reopened['axis']['index']
        self.press('DISP_B', after=60_000_000)
        self.run(60_000_000)
        return dict(slot=slot, start=start, moved=moved, key=key, record=record,
                    reopen_index=index, expected_index=moved)


def test_xt20_slider_applies_keep_every_value(card, request):
    out = Path(tempfile.mkdtemp(prefix='slider-apply-', dir=_out_root()))
    sliders = Sliders(card, out)
    report = dict(steps=[], screenshots=[], settings_before=None)
    try:
        sliders.boot_to_menu()
        sliders.shot('menu-open')
        sliders.to_setup_rows()
        sliders.shot('setup-rows')
        section_row = next(index for index, (key, child) in
                           enumerate(sliders.table_rows(sliders.header(SETUP_SHOW)['parent']))
                           if child == SETUP_SHOW)
        found = sliders.sliders(SETUP_SHOW)
        brightness = next(row for row in found if row['property'] == LCD_BRIGHTNESS)
        color = next(row for row in found if row['property'] == LCD_COLOR)
        report['section'] = dict(row=section_row, table=hex(SETUP_SHOW), sliders=found)
        report['settings_before'] = bytes(
            sliders.board.read_physical(sliders.settings_canonical, sliders.settings_bytes))

        # Each slider twice, with a different value each time, in the order the
        # owner reported: LCD BRIGHTNESS, LCD COLOR, LCD BRIGHTNESS, LCD COLOR.
        plan = [(brightness, 1), (color, 1), (brightness, -2), (color, -2)]
        for index, (slot, direction) in enumerate(plan):
            label = f'{index}-p{slot["property"]}'
            step = sliders.apply(slot, section_row, direction, label)
            step['label'] = label
            report['steps'].append(step)
            applied = step['record']
            # The apply really reached stock's setter: the requested row became
            # the property's value, and the direct path counted it.
            assert applied['property'] == slot['property'], applied
            assert applied['key'] == step['key'], applied
            assert applied['before'] == step['key'], (applied, step['key'])
            assert applied['after'] == step['key'], ('value did not stick', applied)
            # The shared slider applies where the menu stands: the display
            # rows stay on Focal's page (mode 3 or 5) instead of handoff to
            # stock's own SET-UP screen, which only ever ran in mode 5.
            assert applied['menu_open'] == 1 and applied['ui_mode'] in (3, 5), applied
            assert sliders.bank_byte(slot['property']) == step['key'], (
                'the settings bank byte holds another value', slot['property'],
                sliders.bank_byte(slot['property']), step['key'])
            assert step['reopen_index'] == step['expected_index'], (
                'reopen shows another value', step)
        counters = sliders.applies()
        assert counters['direct'] == len(plan), counters
        assert counters['dispatched'] == 0, counters
        sliders.shot('after-applies')

        # Leave the menu and reopen it: the values are stock settings and stay.
        for _ in range(4):
            if not sliders.state()['menu']:
                break
            sliders.press('DISP_B', after=100_000_000)
            sliders.run(80_000_000)
        assert sliders.state()['menu'] == 0, sliders.snap('menu closed')
        assert sliders.state()['mode'] == 3, ('SET-UP -> REC', sliders.state())
        sliders.run(200_000_000)
        sliders.press('EXE_M')
        for _ in range(30):
            if sliders.probe()['active'] == 1 and sliders.state()['menu'] == 1:
                break
            sliders.run(20_000_000)
        assert sliders.probe()['active'] == 1, sliders.snap('menu reopened')
        sliders.run(LCD_LAG)
        sliders.to_setup_rows()
        for slot in (brightness, color):
            opened = sliders.open_slider(slot, section_row)
            value = opened['axis']['index']
            # The last applied value of this slider in the plan.
            wanted = [step for step in report['steps']
                      if step['slot']['property'] == slot['property']][-1]['moved']
            assert value == wanted, ('value lost after menu close', slot['property'],
                                     value, wanted, sliders.snap('reopened'))
            sliders.press('DISP_B', after=60_000_000)
            sliders.run(60_000_000)
        sliders.shot('settings-reopened')
        assert sliders.probe()['error'] == 0, sliders.probe()
        assert sliders.board.failure is None, sliders.board.failure
        report['settings_after'] = bytes(
            sliders.board.read_physical(sliders.settings_canonical, sliders.settings_bytes))
        report['bank'] = {prop: sliders.bank_byte(prop) for prop in (LCD_BRIGHTNESS, LCD_COLOR)}
        for prop in (LCD_BRIGHTNESS, LCD_COLOR):
            last = [step for step in report['steps'] if step['slot']['property'] == prop][-1]
            assert report['bank'][prop] == last['key'], (
                'bank byte after the menu cycle', prop, report['bank'], last['key'])
    finally:
        (out / 'report.json').write_text(json.dumps(report, indent=2, default=str) + '\n')
        sliders.close()
    assert report['steps'], 'no apply steps ran'
