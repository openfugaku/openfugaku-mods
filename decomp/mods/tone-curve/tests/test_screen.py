"""TONE CURVE screen in FirmwareHarness: preview publication against stock's
UI hold, held OK/BACK, and stock availability.

The built tone-curve screen, lib/menu's real overlay key routing
(x70_menu_read_event, with its swallowed-key state) and the lib/session-ui
executor run as built. Declared stubs: the stock key reader boundary and
redraw queue (as lib/menu's overlay tests), OS message send and current
task (as session-ui's tests), the stock settings publication 0x104724c
(counted; it sets the hold byte frame_policy + 0x605c as the real one
does), ui_apply_setting (recorded) and an empty UI queue for the receive.
The hold byte and its acknowledgment are explicit RAM fixtures: RustBoard's
remote cannot land a press inside a publication (it presses only on input
readiness, about 50 ms per accepted press, longer than the publication
takes), so the walkthroughs cannot reach these states through native input.
Availability tests stub stock ui_setting_availability (0x1087430) and the
menu report with declared values; the function_lock walkthrough runs the
real ones on a booted RustBoard. Natively RustBoard reaches no state where stock locks
HIGHLIGHT/SHADOW TONE (SR AUTO and ADV. FILTER menu pages are refused or
never finish an OSD frame; function lock has no X70 1.10 menu node; movie
mode hides them only while recording).
"""
import json
from hashlib import sha256
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests import shared_words
from tools.emulator.prepare.core_devices import system_timers
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source

CURSOR = 0xc90900                     # menu_cursor; no menu active
HOLD = 0xcb6634                       # frame_policy + 0x605c
INPUT = (0xca6cf0 + 0x644, 0xca6cf0 + 0x648)   # ui_input_settings.rec_hight_light / rec_shadow
PROFILE = 0xc9bef0                    # g_00c9bef0; +0xe4/+0xe5 option index
PUBLISH, APPLY_SETTING, AVAILABILITY, MENU_REPORT = 0x104724c, 0x1082800, 0x1087430, 0x8a126c
HIGHLIGHT_KEY, SHADOW_KEY = 0x1b1, 0x1b2   # settings stock answers the rows with
AVAILABLE, LOCKED, HIDDEN = 0, 2, 3
DISPATCH_INTERFACES = 0xcc74c0
KEY_OK, KEY_UP, KEY_DOWN, KEY_S1, KEY_BACK = 1, 2, 3, 7, 9
PRESS, RELEASE = 0, 0x80
FIELDS = ('open', 'selected', 'high', 'shadow', 'initial_high', 'initial_shadow',
          'published_high', 'published_shadow', 'pending', 'draws', 'keys', 'applies',
          'previews', 'publishes', 'oks', 'cancels', 'overlaps', 'held_keys', 'busy_keys',
          'deferred', 'refused', 'status_high', 'status_shadow', 'locked_high', 'locked_shadow')
MAILBOX = ('op', 'setting', 'code', 'requested', 'completed', 'status', 'phase', 'task',
           'dispatches', 'enqueue_status', 'enqueue_sequence')
WAIT_ACK, DONE = 3, 4


class Publication(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('tone-curve')
        cls.manifest = json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in
                           ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        payloads = []
        for region in self.manifest['regions']:
            data = (self.build/region['file']).read_bytes()
            self.assertEqual(sha256(data).hexdigest(), region['sha256'])
            payloads.append((int(region['address'], 16), data))
        self.h = FirmwareHarness(
            firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5', 'overlay48', 'overlay4a', 'overlay4b'),
            ram_fixture=((CURSOR, bytes(0x136c)),), payloads=payloads,
            patches=shared_words.patches(self.manifest['words'], ('kernel0', 'section4', 'section5', 'overlay48', 'overlay4a', 'overlay4b')))
        self.h.attach(system_timers())
        self.messages, self.publishes, self.applied = [], [], []
        self.availability = {HIGHLIGHT_KEY: AVAILABLE, SHADOW_KEY: AVAILABLE}

        def publish(ctx):
            # A publication with the hold already set is the defect under test.
            self.publishes.append(self.h.read(HOLD, 1)[0])
            self.put(HOLD, b'\x01')
            return 0
        self.h.stub(0x103c528, 0, label='declared packet-read boundary; explicit raw packet')
        self.h.stub(0x10dfea4, 0, label='declared asynchronous redraw queue')
        self.h.stub(0x9c19e0, 0x24, label='declared UI task identity')
        self.h.stub(0x9c2d64, lambda c: self.messages.append(c.arg(0)) or 0,
                    label='declared OS message send; no completion synthesized')
        self.h.stub(PUBLISH, publish, label='declared settings publication; sets the stock UI hold')
        self.h.stub(APPLY_SETTING, lambda c: self.applied.append((c.arg(0), c.arg(1))) or 0,
                    label='declared ui_apply_setting')
        self.h.stub(AVAILABILITY, lambda c: self.availability.get(c.arg(0), AVAILABLE) if c.arg(1) == 5 else 0,
                    label='declared stock availability per setting, SHOOTING MENU context')
        self.h.stub(MENU_REPORT, 0, label='declared menu report: not Q')
        # Declared OS interface for the receive the override falls through
        # to once nothing is deferred: current interface 0, empty queue. The
        # two methods sit at stock code addresses this path never runs
        # (UI-loop helpers 0x103e024, 0x106e8a8), as harness stubs need.
        interface, current, poll = self.h.alloc(0x1630), 0x103e024, 0x106e8a8
        self.put(DISPATCH_INTERFACES, struct.pack('<I', interface))
        self.put(interface + 0x1618, struct.pack('<I', current))
        self.put(interface + 0xc4, struct.pack('<I', poll))
        self.h.stub(current, 0, label='declared OS current interface')
        self.h.stub(poll, 0xffffffce, label='declared empty UI queue (-50)')
        self.put(0xcbd3e0, struct.pack('<I', 3))       # REC
        # The routine harness bypasses screen-on packet and publication setup.
        self.call('menu_input_boot')
        self.call('session_ui_boot')
        self.call('x70_menu_shooting_init')
        # Profile and input settings at 0 (option index 2); the screen open
        # on 0/0 with both items available.
        self.put(PROFILE + 0xe4, b'\x02\x02')
        for address in INPUT:
            self.put(address, struct.pack('<I', 2))
        state = dict.fromkeys(FIELDS, 0)
        state['open'] = 1
        self.put(self.symbols['tone_curve'], struct.pack('<%di' % len(FIELDS), *(state[f] for f in FIELDS)))
        self.assertEqual(self.call('x70_menu_overlay_open_flags', self.symbols['tone_curve_screen'], 1), 0)

    def put(self, address, raw):
        self.h.board.write_memory(address & 0x3fffffff, raw, 0)

    def call(self, name, *args):
        result = self.h.call(self.symbols[name], args=args, max_instructions=400_000, record_stores=True)
        self.assertTrue(result['returned'] and not result['failure'], result['failure'])
        value = result['return_value']
        return value - (1 << 32) if value >= 1 << 31 else value

    def key(self, code, phase=PRESS):
        """One physical key event through lib/menu's overlay routing."""
        packet = self.h.alloc(16, data=struct.pack('<2I2HI', code, 0, phase, 0, 0))
        return self.call('x70_menu_read_event', packet)

    def tap(self, code):
        self.key(code, PRESS)
        self.key(code, RELEASE)

    def state(self):
        return dict(zip(FIELDS, struct.unpack('<%di' % len(FIELDS),
                                              self.h.read(self.symbols['tone_curve'], 4 * len(FIELDS)))))

    def mailbox(self):
        return dict(zip(MAILBOX, struct.unpack('<5Ii5I', self.h.read(self.symbols['session_ui_mailbox'], 44))))

    def inputs(self):
        return tuple(2 - struct.unpack('<I', self.h.read(a, 4))[0] for a in INPUT)

    def shown(self):
        return self.call('x70_menu_overlay_shows', self.symbols['tone_curve_screen'])

    def execute(self):
        """The UI task takes the posted EXEC message, hold clear."""
        self.call('session_ui_execute', 0)

    def acknowledge(self):
        """Stock takes the publication's acknowledgment (fixture: hold
        cleared), then the UI loop's next receive."""
        self.put(HOLD, b'\x00')
        output, data = self.h.alloc(16), self.h.alloc(84)
        self.put(output, struct.pack('<HBBII', 0, 0, 1, 84, data))
        self.call('dispatch_poll_message', 1, output)

    def test_presses_during_a_publication_coalesce(self):
        self.tap(KEY_UP)
        self.assertEqual(self.inputs(), (1, 0))           # previewed at once
        self.assertEqual(self.h.read(PROFILE + 0xe4, 2), b'\x02\x02')  # profile untouched
        posted = len(self.messages)
        self.assertGreaterEqual(posted, 1)
        self.execute()
        self.assertEqual(self.publishes, [0])
        self.assertEqual(self.mailbox()['phase'], WAIT_ACK)
        # Three presses read while the hold is set: previewed, not published.
        for code in (KEY_UP, KEY_DOWN, KEY_UP):
            self.tap(code)
        self.assertEqual(self.inputs(), (2, 0))
        self.assertEqual(self.publishes, [0])
        self.assertEqual(len(self.messages), posted)      # coalesced, no new request
        self.assertEqual(self.state()['held_keys'], 3)
        # Acknowledgment: one more run publishes the latest values.
        self.acknowledge()
        self.assertEqual(self.publishes, [0, 0])
        self.assertEqual(self.state()['published_high'], 4)  # signed half units
        self.acknowledge()
        self.assertEqual(self.mailbox()['phase'], DONE)
        self.assertEqual(self.publishes, [0, 0])
        state = self.state()
        self.assertEqual((state['overlaps'], state['refused'], state['applies']), (0, 0, 0))

    def held_across_acknowledgment(self, code):
        """UP, then code pressed during its publication and still held while
        the acknowledgment arrives; released afterwards."""
        self.tap(KEY_UP)
        self.execute()
        self.assertEqual(self.key(code, PRESS), 1)        # taken, swallowed until release
        state = self.state()
        self.assertEqual((state['deferred'], state['open']), (1, 1))
        self.assertTrue(self.shown())
        self.acknowledge()                                # the held action runs here
        self.assertFalse(self.shown())
        self.assertEqual(self.state()['open'], 0)
        self.key(code, RELEASE)                           # swallowed; nothing more happens
        self.assertFalse(self.shown())
        self.assertEqual(self.state()['overlaps'], 0)

    def test_ok_held_across_the_acknowledgment_keeps_the_values(self):
        self.held_across_acknowledgment(KEY_OK)
        self.assertEqual(self.state()['oks'], 1)
        self.assertEqual(len(self.applied), 1)            # HIGHLIGHTS +1 applied
        self.assertEqual(self.inputs(), (1, 0))
        self.assertEqual(self.publishes, [0])

    def test_back_held_across_the_acknowledgment_restores_and_publishes(self):
        self.held_across_acknowledgment(KEY_BACK)
        self.assertEqual(self.state()['cancels'], 1)
        self.assertEqual(self.applied, [])
        self.assertEqual(self.inputs(), (0, 0))
        self.assertEqual(self.h.read(PROFILE + 0xe4, 2), b'\x02\x02')
        self.assertEqual(self.publishes, [0, 0])          # the restored values, hold clear

    def test_ok_while_a_publication_is_queued_runs_after_it(self):
        self.tap(KEY_UP)                                  # EXEC posted, not yet run
        self.assertEqual(self.key(KEY_OK, PRESS), 1)
        self.execute()                                    # publishes, asks to run again
        self.assertEqual(self.publishes, [0])
        self.assertTrue(self.shown())
        self.acknowledge()
        self.assertFalse(self.shown())
        self.assertEqual(len(self.applied), 1)
        self.key(KEY_OK, RELEASE)
        self.assertEqual(self.publishes, [0])

    def test_back_restores_the_input_settings_only(self):
        self.tap(KEY_UP)
        self.execute()
        self.acknowledge()
        self.acknowledge()
        self.assertEqual(self.mailbox()['phase'], DONE)
        self.key(KEY_BACK, PRESS)
        self.assertFalse(self.shown())
        self.assertEqual(self.inputs(), (0, 0))
        self.assertEqual(self.applied, [])
        self.assertEqual(self.h.read(PROFILE + 0xe4, 2), b'\x02\x02')


    def test_half_press_keeps_and_passes_to_stock(self):
        """S1 leaves for shooting as from stock's popups, which apply their
        highlighted choice; the half-press itself reaches stock."""
        self.tap(KEY_UP)
        self.execute()
        self.acknowledge()
        self.acknowledge()
        self.assertEqual(self.mailbox()['phase'], DONE)
        self.assertEqual(self.key(KEY_S1, PRESS), 0)      # stock takes the half-press
        self.assertFalse(self.shown())
        self.assertEqual(self.state()['oks'], 1)
        self.assertEqual(len(self.applied), 1)            # HIGHLIGHTS +1 applied
        self.assertEqual(self.inputs(), (1, 0))
        self.assertEqual(self.key(KEY_S1, RELEASE), 0)

    def test_half_press_during_a_publication_keeps_after_it(self):
        self.tap(KEY_UP)                                  # EXEC posted, not yet run
        self.assertEqual(self.key(KEY_S1, PRESS), 0)
        self.assertTrue(self.shown())
        self.execute()
        self.acknowledge()
        self.assertFalse(self.shown())
        self.assertEqual(len(self.applied), 1)

    def list_node(self, shooting_menu):
        node = self.symbols['ui_shooting_menu_node'] if shooting_menu else 0
        self.put(CURSOR, struct.pack('<I', node))

    def rows(self):
        return dict(tone=(self.call('tone_curve_row_visible', 0), self.call('tone_curve_row_disabled', 0)),
                    shadow=(self.call('tone_curve_shadow_visible', 0), self.call('tone_curve_shadow_disabled', 0)))

    def test_shooting_menu_row_follows_stock_for_both(self):
        self.list_node(True)
        cases = {(AVAILABLE, AVAILABLE): (1, 0), (LOCKED, AVAILABLE): (1, 0), (AVAILABLE, LOCKED): (1, 0),
                 (LOCKED, LOCKED): (1, 1), (HIDDEN, LOCKED): (1, 1), (HIDDEN, HIDDEN): (0, 1)}
        for (high, shadow), (visible, disabled) in cases.items():
            self.availability = {HIGHLIGHT_KEY: high, SHADOW_KEY: shadow}
            rows = self.rows()
            self.assertEqual(rows['tone'][0], visible, (high, shadow))
            if visible:
                self.assertEqual(rows['tone'][1], disabled, (high, shadow))
            self.assertEqual(rows['shadow'][0], 0)            # hidden in SHOOTING MENU

    def test_parent_row_queries_use_render_context_instead_of_child_cursor(self):
        # UILIB paints SHOOTING MENU while UI holds a popup/card cursor.
        self.list_node(False)
        self.h.stub(self.symbols['x70_menu_list_node'], self.symbols['ui_shooting_menu_node'],
                    label='declared lib/menu rendered-list query boundary: SHOOTING parent')
        self.assertEqual(self.rows()['shadow'][0], 0)
        # Q queries retain their separate context, even while the UI cursor
        # names SHOOTING MENU; do not hide its stock SHADOW TONE tile.
        self.list_node(True)
        self.h.unstub(self.symbols['x70_menu_list_node'])
        self.h.stub(self.symbols['x70_menu_list_node'], 0,
                    label='declared lib/menu rendered-list query boundary: Q')
        self.assertEqual(self.rows()['shadow'][0], 1)

    def test_q_tiles_answer_as_the_stock_rows(self):
        self.list_node(False)
        for status, (visible, disabled) in ((AVAILABLE, (1, 0)), (LOCKED, (1, 1)), (HIDDEN, (0, None))):
            self.availability = {HIGHLIGHT_KEY: status, SHADOW_KEY: status}
            rows = self.rows()
            for name in ('tone', 'shadow'):
                self.assertEqual(rows[name][0], visible, (name, status))
                if disabled is not None:
                    self.assertEqual(rows[name][1], disabled, (name, status))

    def test_a_locked_item_cannot_be_chosen_or_changed(self):
        self.list_node(True)
        self.availability = {HIGHLIGHT_KEY: LOCKED, SHADOW_KEY: AVAILABLE}
        self.call('tone_curve_run', 0)
        state = self.state()
        self.assertEqual((state['locked_high'], state['locked_shadow'], state['selected']), (1, 0, 1))
        self.tap(KEY_UP)                                  # SHADOWS +1
        self.tap(4)                                       # LEFT: HIGHLIGHTS is locked
        self.assertEqual(self.state()['selected'], 1)
        self.tap(KEY_UP)                                  # still SHADOWS: +2
        self.assertEqual(self.inputs(), (0, 2))
        self.execute()
        self.acknowledge()
        self.acknowledge()
        self.key(KEY_OK, PRESS)                           # nothing outstanding: kept now
        self.assertEqual([setting for setting, _ in self.applied], [0x1b2])  # SHADOW only
        self.assertFalse(self.shown())


if __name__ == '__main__':
    unittest.main(verbosity=2)
