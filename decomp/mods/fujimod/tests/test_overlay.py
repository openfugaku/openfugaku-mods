"""Execute the real build overlay and toggle in FirmwareHarness; no camera.

OSD queuing and asynchronous redraw are explicit substituted boundaries.
Full stock rendering is covered by render_footer.py.
"""
from hashlib import sha256
from pathlib import Path
import json
import struct
import unittest
from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.core_devices import system_timers
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs


SETTINGS_FILE = b'SETTINGS.JSN\0'
SETTINGS_TEMP = b'SETTINGS.TMP\0'
SETTINGS_SAVE = [('write', SETTINGS_TEMP), ('read', SETTINGS_TEMP),
                 ('write', SETTINGS_FILE), ('read', SETTINGS_FILE), ('delete', SETTINGS_TEMP)]


class BuildOverlayTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('fujimod')
        cls.manifest = modtest.load_manifest(cls.build)
        # A shared build holds other mods' hooks too: keep this mod's own words.
        cls.manifest['words'] = [w for w in cls.manifest['words'] if w['mod'] == 'fujimod']
        cls.native_mode_address = StockInputs(cls.manifest['target']).fact('ui_mode')
        with (cls.build/'mods.elf').open('rb') as stream:
            table = ELFFile(stream).get_section_by_name('.symtab')
            cls.symbols = {s.name: s['st_value'] for s in table.iter_symbols()}
            cls.glyph_count = table.get_symbol_by_name('fujimod_glyphs')[0]['st_size'] // struct.calcsize('<BBBBHH')

    def setUp(self):
        self.start()

    def start(self, words=()):
        """words: declared (address, word) changes to the verified payload."""
        payloads = []
        for region in self.manifest['regions']:
            data = (self.build/region['file']).read_bytes()
            self.assertEqual(sha256(data).hexdigest(), region['sha256'])
            base = int(region['address'], 16)
            data = bytearray(data)
            for address, word in words:
                offset = (address & ~0x40000000) - base
                if 0 <= offset <= len(data) - 4:
                    data[offset:offset+4] = struct.pack('<I', word)
            payloads.append((base, bytes(data)))
        self.h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5', 'overlay48'),
            ram_fixture=((0xc90900, bytes(0x136c)),), payloads=payloads,
            patches=tuple((int(w['address'], 16), struct.pack('<I', int(w['new'], 16))) for w in self.manifest['words']))
        self.h.attach(system_timers())
        self.h.write(self.native_mode_address, struct.pack('<I', 3))  # REC with no menu
        self.draws, self.posts = [], []
        # Present is the queuing boundary for these tests and never invokes the
        # painter. Painter tests register their own raster observer below;
        # DriverHarness permits only one registration per target.
        for name in ('overlay_draw_active_aux_text', 'x70_screen_cache_present'):
            self.h.stub(self.symbols[name], lambda c, name=name: self.draws.append(name) or 0,
                        label='explicit OSD queuing boundary: '+name)
        self.h.stub(self.symbols['x70_menu_redraw'], lambda c: self.posts.append(1) or 0,
                    label='explicit asynchronous redraw boundary')
        for name in ('x70_screen_cache_begin', 'x70_screen_cache_end'):
            self.h.stub(self.symbols[name], 0, label='explicit cache transaction boundary; cache tests execute it')
        self.call('fujimod_init')
        name = b'build_overlay\0'
        self.overlay_action = self.call('FM_Action_find', self.h.alloc(len(name), data=name))
        self.assertNotEqual(self.overlay_action, 0xffffffff)
        self.action_result = self.h.alloc(256)

    def call(self, name, *args):
        result = self.h.call(self.symbols[name], args, max_instructions=2_000_000)
        self.assertTrue(result['returned'], result.get('failure'))
        return result['return_value']

    def assert_overlay(self, visible):
        self.draws.clear()
        self.call('x70_menu_overlay_aux')
        self.assertEqual(self.draws.count('x70_screen_cache_present'), int(visible))
        self.assertEqual(self.draws.count('x70_osd_raster_in_group'), 0)

    def overlay_choice_state(self):
        self.assertEqual(self.call('FM_Action_get', self.overlay_action, self.action_result), 0)
        # FM_Action's count and current follow its kind and status flags.
        return struct.unpack('<iI', self.h.read(self.action_result + 8, 8))

    def test_global_draw_and_devtools_action_notifications(self):
        self.assertEqual(self.overlay_choice_state(), (2, 0))
        for index, caption in enumerate((b'OFF\0', b'ON\0')):
            self.assertEqual(self.call('FM_Action_getOption', self.overlay_action, index, self.action_result), 0)
            # A leaf choice has neither a child page nor a caption resource.
            header = struct.Struct('<I?3xII')
            self.assertEqual(header.unpack(self.h.read(self.action_result, header.size)), (index, True, 0, 0))
            self.assertEqual(self.h.read(self.action_result + header.size, len(caption)), caption)
        self.stub_hint_size()
        notifications = []
        self.h.observe(self.symbols['FM_SettingsChanged_emit'],
                       lambda c: notifications.append(('settings', c.u32(c.arg(0)))),
                       label='observe the saved overlay preference notification')
        self.h.observe(self.symbols['FM_MenuChanged_emit'],
                       lambda c: notifications.append(('menu',)),
                       label='observe menu refresh notifications')
        # A save request notifies settings and its menu subscriber first.
        # The action provider then emits its own menu change.
        expected = [('settings', self.symbols['build_overlay_settings']), ('menu',), ('menu',)]
        for active, node in ((0, 0), (1, 0xa93fe0), (1, 0xa9018c), (1, 0xa9cc2c)):
            with self.subTest(active=active, node=hex(node)):
                self.h.write(0xc91c68, struct.pack('<I', active))
                self.h.write(0xc90900, struct.pack('<I', node))
                if active:
                    # BACK EXIT reserves the left end of the menu help bar.
                    self.call('x70_menu_grid_resource', 1, 19, 0x814)
                self.assert_overlay(bool(self.overlay_choice_state()[1]))
                for value in (1, 0):
                    notifications.clear()
                    self.assertEqual(self.call('FM_Action_apply', self.overlay_action, value), 0)
                    self.assertEqual(notifications, expected)
                    self.assertEqual(self.overlay_choice_state(), (2, value))
                    self.assert_overlay(bool(value))
        notifications.clear()
        self.assertEqual(self.call('FM_Action_apply', self.overlay_action, 2), 1)
        self.assertEqual(notifications, [])
        self.assertEqual(self.overlay_choice_state(), (2, 0))
        self.assertEqual(self.posts, [])
        self.assert_overlay(False)

    def stub_hint_size(self):
        self.h.stub(self.symbols['overlay_get_resource_grid_size'],
                    lambda c: c.write(c.arg(1), bytes((8, 2))) or 0, label='declared 8x2-cell hint resources')

    def test_menu_footer_takes_the_end_of_the_bar_clear_of_the_hints(self):
        """The hints on screen (moved by a theme layout) choose the footer's
        end of the help bar; hints at both ends hide it."""
        layout, shift, brands = self.symbols['overlay_read'], [0], []
        self.start(((self.symbols['x70_menu_footer_layout'], layout),))
        self.assertEqual(self.call('FM_Action_apply', self.overlay_action, 1), 0)
        self.h.write(0xc91c68, struct.pack('<I', 1))
        def move(c):
            if c.arg(0) != 0x814:
                return 0
            for index in (1, 2):
                edge = struct.unpack('<i', c.read(c.arg(index), 4))[0]
                c.write(c.arg(index), struct.pack('<i', edge+shift[0]))
            return 0
        self.h.stub(layout, move, label='declared theme footer placement')
        self.stub_hint_size()
        self.h.stub(self.symbols['x70_osd_raster_in_group'],
            lambda c: (brands.append(c.arg(1)) or 1) if c.arg(3) == self.symbols['fujimod_brand_raster'] else 1,
            label='observe native wordmark/glyph upload submission boundary')
        # (theme shift, (resource, column, row) hints drawn this render, side),
        # X70 hides the footer before the first hint. Stock BACK EXIT at 0..180
        # clears the right block, which starts near x 253 for a date version;
        # CUPERTINO's at 105..285 reaches both that block and the left block,
        # which ends near x 467, so it hides the footer; X100VI's at 472..652
        # clears the left block. A render that draws no hint keeps the retained
        # BACK EXIT's side; a hint the theme leaves at 315..495 leaves neither
        # end clear; a resource ending at the help bar's top (row 17) and a
        # hint plate's corner bitmap are not hints; a full-screen editor's
        # raised hint (row 18) is.
        back, other, corner = 0x814, 0x815, 0xff0003d9
        for shift[0], hints, side in (
                (0, (), 2), (0, ((back, 1, 19),), 0), (105, ((back, 1, 19),), 2),
                (472, ((back, 1, 19),), 1), (472, (), 1),
                (472, ((back, 1, 19), (other, 15, 19)), 2),
                (0, ((back, 1, 19), (other, 15, 17), (corner, 15, 19)), 0),
                (0, ((other, 15, 18),), 2)):
            with self.subTest(shift=shift[0], hints=hints):
                for resource, column, row in hints:
                    self.assertEqual(self.call('x70_menu_grid_resource', column, row, resource) & 0xffffffff,
                                     0xffffffff)
                self.assert_overlay(side != 2)
                self.assertEqual(struct.unpack('<I', self.h.read(self.symbols['fujimod_footer_side'], 4))[0], side)
                if side != 2:
                    # Generated build identity changes line width and thus
                    # the wordmark's declared footer position.
                    brand_x = struct.unpack('<h', self.h.read(
                        self.symbols['fujimod_brand_at'] + side * 4, 2))[0]
                    brands.clear()
                    self.call('paint_footer')
                    self.assertEqual(brands, [brand_x])

    def test_playback_never_presents_the_build_footer(self):
        self.assertEqual(self.call('FM_Action_apply', self.overlay_action, 1), 0)
        self.h.write(self.native_mode_address,struct.pack('<I',4))
        for active in (0,1):
            self.h.write(0xc91c68,struct.pack('<I',active))
            self.assert_overlay(False)

    def test_live_painter_keeps_the_wordmark_and_build_number(self):
        self.assertEqual(self.call('FM_Action_apply', self.overlay_action, 1), 0)
        self.h.write(self.native_mode_address,struct.pack('<I',3))
        self.h.write(0xc91c68,bytes(4))
        calls=[]
        self.h.stub(self.symbols['x70_osd_raster_in_group'],
            lambda c: calls.append(tuple(c.arg(i) for i in range(4))) or 1,
            label='observe native wordmark/glyph upload submission boundary')
        self.call('paint_live')
        brand = struct.unpack('<hh', self.h.read(self.symbols['fujimod_live_brand_at'], 4))
        self.assertEqual(calls[0], (1, *brand, self.symbols['fujimod_brand_raster']))
        x, y, text = struct.unpack('<hhI', self.h.read(self.symbols['fujimod_live_version'], 8))
        expected = []
        while (ch := self.h.read(text, 1)[0]):
            text += 1
            for index in range(self.glyph_count):
                code, width, advance, _, _, _ = struct.unpack('<BBBBHH',
                    self.h.read(self.symbols['fujimod_glyphs'] + index*8, 8))
                if code == ch:
                    expected.append((1, x, y, self.symbols['fujimod_glyph_rasters'] + index*8))
                    x += advance
                    break
        self.assertEqual(calls[1:], expected)

    def boot_with_card(self, card):
        # Only the card transport and timer scheduling are substituted. The
        # generated codecs and shared document save/load state machine execute.
        self.h.stub(self.symbols['ui_sys_start_timer'], 0, label='declared timer boundary; ticks driven explicitly')
        self.h.stub(self.symbols['FM_Cardio_ready'], 1, label='declared mounted card')
        self.h.stub(self.symbols['FM_Cardio_busy'], 0, label='declared serialized card transport')
        self.h.write(self.native_mode_address, struct.pack('<I', 3))
        self.h.write(self.symbols['ui_current_operation_status'] + 70*2, struct.pack('<H', 4))

        self.transfers = []

        def transfer(context, operation):
            job, folder, name = [context.arg(i) for i in range(3)]
            self.assertEqual(context.read(folder, 8), b'FUJIMOD\0')
            path = context.read(name, len(SETTINGS_FILE))
            self.assertIn(path, (SETTINGS_FILE, SETTINGS_TEMP))
            self.transfers.append((operation, path))
            if operation == 'delete':
                self.assertEqual(path, SETTINGS_TEMP)
                del card[path]
                state, status, length = 2, 0, 0
            elif operation == 'write':
                buffer, capacity = context.arg(3), context.arg(4)
                card[path] = context.read(buffer, capacity)
                state, status, length = 2, 0, capacity
            elif path in card:
                buffer, capacity = context.arg(3), context.arg(4)
                raw = card[path]
                self.assertLess(len(raw), capacity)
                context.write(buffer, raw + b'\0')
                state, status, length = 2, 0, len(raw)
            else:
                # Public card-service missing-entry status (filesystem 7/8 map to 6).
                state, status, length = 3, 6, 0
            # FM_CardioJob: state +0, status +8, length +20 (header).
            context.write(job, struct.pack('<I', state))
            context.write(job + 8, struct.pack('<I', status))
            context.write(job + 20, struct.pack('<I', length))
            return 0

        for operation in ('read', 'write', 'delete'):
            self.h.stub(self.symbols['FM_Cardio_' + operation],
                        lambda c, operation=operation: transfer(c, operation),
                        label='declared in-memory settings file transport: ' + operation)
        self.call('fujimod_settings_boot')
        self.pump_settings()

    def pump_settings(self):
        for _ in range(4):
            self.call('x70_settings_tick', self.symbols['build_overlay_settings'])

    def test_off_and_on_survive_fresh_runtime(self):
        card = {}
        self.boot_with_card(card)
        self.assert_overlay(False)  # Missing file defaults OFF.
        for value in (1, 0):
            # The settings service also increments revision on a successful load.
            revision = self.symbols['build_overlay_settings'] + 32 + 15 * 4
            before, = struct.unpack('<I', self.h.read(revision, 4))
            self.transfers.clear()
            self.assertEqual(self.call('FM_Action_apply', self.overlay_action, value), 0)
            self.pump_settings()
            self.assertEqual(self.transfers, SETTINGS_SAVE)
            self.assertNotIn(SETTINGS_TEMP, card)
            # Revision, requested and completed must all reflect this edit.
            self.assertEqual(struct.unpack('<3I', self.h.read(revision, 12)), (before + 1,) * 3)
            self.assertEqual(json.loads(card[SETTINGS_FILE]),
                             {'dev_tools': {'build_overlay': True}} if value == 1 else {})
            self.setUp()  # Fresh payload and settings runtime; only card bytes survive.
            self.boot_with_card(card)
            self.assertEqual(self.overlay_choice_state(), (2, value))
            self.assert_overlay(bool(value))

    def test_presentation_modes_persist_and_invalid_modes_leave_state_unchanged(self):
        for index, label in enumerate(('compositor', 'copy', 'off')):
            with self.subTest(mode=label):
                self.setUp()
                card = {}
                self.boot_with_card(card)
                self.transfers.clear()
                self.assertEqual(self.call('x70_screen_cache_set_mode', index), 0)
                self.pump_settings()
                self.assertEqual(self.transfers, SETTINGS_SAVE)
                self.assertNotIn(SETTINGS_TEMP, card)
                expected = {} if label == 'copy' else {'dev_tools': {'overlay_rendering': label}}
                self.assertEqual(json.loads(card[SETTINGS_FILE]), expected)
                self.setUp()
                self.boot_with_card(card)
                self.assertEqual(int.from_bytes(self.h.read(self.symbols['x70_screen_cache_mode'], 4), 'little'), index)
                self.assertEqual(self.call('x70_screen_cache_set_mode', 3), 0xffffffff)
                self.assertEqual(int.from_bytes(self.h.read(self.symbols['x70_screen_cache_mode'], 4), 'little'), index)

    def test_invalid_saved_value_does_not_replace_live_state(self):
        self.assertEqual(self.call('FM_Action_apply', self.overlay_action, 1), 0)
        self.boot_with_card({SETTINGS_FILE: b'{"dev_tools":{"build_overlay":"off"}}'})
        self.assert_overlay(True)

    def test_registration_is_idempotent_and_rejects_null(self):
        self.assertEqual(self.call('FM_Action_apply', self.overlay_action, 1), 0)
        self.assertEqual(self.call('x70_screen_overlay_register', 0), 0xffffffea)   # -22, recorded
        self.call('fujimod_init')
        self.assert_overlay(True)


if __name__ == '__main__':
    unittest.main()
