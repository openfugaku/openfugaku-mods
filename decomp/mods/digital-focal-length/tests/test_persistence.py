"""SETTINGS.JSN persistence decisions on the native ARM image build."""
from pathlib import Path
import struct
import json
import unittest

import pytest

from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.walkthroughs.inventory import Inventory

SETTING = 0x14
# struct x70_settings_file (lib/settings/include/x70_settings.h): callbacks,
# io.errors/io.last_error, requested/completed/failed and registered.
DECODE, ENCODE, ERRORS, LAST_ERROR = 8, 12, 60, 64
REQUESTED, COMPLETED, FAILED, REGISTERED = 96, 100, 104, 108
# lib/settings/settings.c starts struct document with state, length, valid.
DOCUMENT_STATE, DOCUMENT_VALID, READY = 0, 8, 2
# Ten int fields and two 64-bit owner masks precede the medium.
DOCUMENT_MEDIUM = 56


class PersistenceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.shared('x70-release')
        cls.inventory = Inventory(cls.build)
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                                ELFFile(stream).get_section_by_name('.symtab').iter_symbols() if s.name})

    def setUp(self):
        self.f = NativeFixture(self.build)
        self.ui_task = False
        self.mounted = False
        self.teleconverter_available = None
        self.posts = self.f.h.alloc(4)
        # The UI-task queue is outside this isolated call; record its use.
        self.f.h.stub(self.symbols['x70_menu_post'], 0, label='Isolated UI-task post boundary')
        # NativeFixture records kernel timer starts without running them;
        # drive the settings timer explicitly, including card removal.
        # The current profile image stays in RAM; its NAND body copy is a
        # storage-service boundary outside these calls.
        for name in ('ui_backup_read_body', 'ui_backup_write_body'):
            self.f.h.stub(self.symbols[name], 0, label='Isolated backup body storage boundary')
        self.assertEqual(self.f.call(self.symbols['x70_settings_start'],
                                     (self.symbols['focal_length_settings'], 300)), 0)

    def word(self, name):
        return self.f.get(self.symbols[name])

    def requested(self):
        return self.f.get(self.symbols['focal_length_settings'] + REQUESTED)

    def code(self, step):
        return self.f.call(self.symbols['uicom_map_setting_code'], (SETTING, step, 3, 1))

    def saved_step(self):
        value = self.f.call(self.symbols['ui_setting_get_current_profile_value'], (SETTING, 0))
        return self.f.call(self.symbols['uicom_map_setting_code'], (SETTING, value, 1, 3))

    def user_choice(self, step):
        self.f.call(self.symbols['focal_length_user_choice'], (SETTING, self.code(step), 0))

    def store(self, address, value):
        """Mod data is a declared payload the host may not write: the stock
        copy routine (app_copy_bytes) stores the lib/settings state instead."""
        source = self.f.h.alloc(4, data=struct.pack('<I', value & 0xffffffff))
        self.f.call(self.symbols['app_copy_bytes'], (address, source, 4))

    def field(self, offset, value=None):
        address = self.symbols['focal_length_settings'] + offset
        if value is not None:
            self.store(address, value)
        value = self.f.get(address)
        return value - (1 << 32) if value & 0x80000000 else value

    def decode(self, text):
        """The owner callback alone, as lib/settings calls it."""
        data = text.encode('ascii')
        address = self.f.h.alloc(len(data) + 1, data=data + b'\0')
        decode = self.f.get(self.symbols['focal_length_settings'] + DECODE)
        result = self.f.call(decode, (address, len(data)))
        return result - (1 << 32) if result & 0x80000000 else result

    def load(self, text, reload=False):
        """lib/settings apply_section: decode, then mark the owner loaded from
        this card; a rejected section on a reload is reset by decoding {}."""
        # A loaded document belongs to a mounted SD card. Keep the real
        # media epoch so removal fails pending saves for that medium.
        if not self.mounted:
            self.f.h.stub(self.symbols['FM_Cardio_ready'], 1, label='Mounted SD card')
            self.mounted = True
        self.store(self.symbols['documents'] + DOCUMENT_MEDIUM, self.f.call(self.symbols['FM_Cardio_mediaEpochSeen'], ()) + 1)
        result = self.decode(text)
        self.field(REGISTERED, 2)
        self.store(self.symbols['documents'] + DOCUMENT_STATE, READY)
        self.store(self.symbols['documents'] + DOCUMENT_VALID, 1)
        if result < 0:
            self.field(ERRORS, self.field(ERRORS) + 1)
            if reload:
                self.assertEqual(self.decode('{}'), 1)
        return result

    def load_remembering(self, text, reload=False):
        """Load a fixture with Remember Zoom explicitly enabled."""
        document = json.loads(text)
        document['remember_zoom'] = True
        return self.load(json.dumps(document, separators=(',', ':')), reload=reload)

    def remove_card(self):
        """Run lib/settings unload through cardio's media epoch, so the real
        library records the result of each interrupted save."""
        self.f.call(self.symbols['FM_CardioQueue_removed'], ())
        self.f.call(self.symbols['x70_settings_tick'], (self.symbols['focal_length_settings'],))
        self.assertEqual(self.field(REGISTERED), 1)

    def save_completes(self):
        self.field(COMPLETED, self.field(REQUESTED))

    def saved_text(self):
        """The section as the next SETTINGS.JSN save emits it (compact writer)."""
        out = self.f.h.alloc(512)
        writer = self.f.h.alloc(36, data=struct.pack('<9i', out, 512, 0, 0, 0, 0, 0, 0, 0))
        encode = self.f.get(self.symbols['focal_length_settings'] + ENCODE)
        self.assertLess(self.f.call(encode, (writer,)), 0x80000000)
        length, error = struct.unpack('<2i', self.f.h.read(writer + 8, 8))
        self.assertEqual(error, 0)
        return self.f.h.read(out, length).decode('ascii')

    def test_label_survives_the_real_ordered_shooting_menu_bind(self):
        """The stock row keeps its custom label after binding reorders rows."""
        menu_layout = self.inventory.camera_catalog.menu_layout
        record_size = menu_layout.caption_words * 4

        features = [item for item in self.inventory.items.values()
                    if item['label_text'] == 'DIGITAL FOCAL LENGTH']
        self.assertEqual(len(features), 1, features)
        feature, = features
        apply = self.f.get(self.symbols['fm_feature_choices'] + 12)
        self.f.call(apply, (feature['address'], 0))
        self.assertEqual(self.f.call(self.symbols['fm_feature_hidden'], (feature['key'],)), 0)

        # Establish the shown state before the late SHOOTING MENU bind resets
        # stock records and applies menu-order. The bound event must reapply it.
        self.f.initialize_stage('overlays')

        def row_index(children, key):
            for index in range(64):
                row_key, = struct.unpack('<i', self.f.h.read(
                    children + index * menu_layout.row_size, 4))
                if row_key == menu_layout.sentinel:
                    break
                if row_key == key:
                    return index
            self.fail(f'shooting menu has no row {key:#x}')

        def record_words(records, index):
            return struct.unpack('<II', self.f.h.read(records + index * record_size, 8))

        stock = self.symbols['ui_shooting_menu_children']
        live = self.symbols['x70_menu_shooting_children']
        records = self.symbols['x70_menu_shooting_records']
        stock_index = row_index(stock, 0x6b)
        live_index = row_index(live, 0x6b)
        self.assertNotEqual(live_index, stock_index, 'menu-order must exercise a moved row')
        label = self.symbols['focal_length_menu_label']
        self.assertEqual(self.word('focal_length_label_status'), 1)
        stock_words = record_words(self.symbols['ui_shooting_menu_records'], stock_index)
        self.assertEqual(self.f.get(label + 12), stock_words[0])
        self.assertEqual(record_words(records, live_index), (label, label))

        # Visibility publication must restore and then reapply the label on
        # the row's post-order index.
        self.f.call(apply, (feature['address'], 1))
        self.assertEqual(self.f.call(self.symbols['fm_feature_hidden'], (feature['key'],)), 1)
        self.assertEqual(record_words(records, live_index), stock_words)
        self.f.call(apply, (feature['address'], 0))
        self.assertEqual(self.f.call(self.symbols['fm_feature_hidden'], (feature['key'],)), 0)
        self.assertEqual(record_words(records, live_index), (label, label))

    def test_preferences_round_trip_independently(self):
        for remember in (False, True):
            for upscale in (False, True):
                with self.subTest(remember=remember, upscale=upscale):
                    text = json.dumps(dict(remember_zoom=remember, upscale_jpeg=upscale))
                    self.assertEqual(self.load(text), 1)
                    saved = json.loads(self.saved_text())
                    self.assertEqual(saved.get('remember_zoom', False), remember)
                    self.assertEqual(saved.get('upscale_jpeg', False), upscale)
                    self.assertEqual(self.word('FM_teleconverter_remember'), remember)

    def test_fresh_defaults_do_not_remember_or_restore_focal_length(self):
        self.assertEqual(self.word('FM_teleconverter_remember'), 0)
        self.assertEqual(self.word('FM_teleconverter_upscale'), 0)
        before = self.requested()
        self.assertEqual(self.load('{"focal_length":"50mm"}'), 1)
        self.assertEqual(self.word('focal_length_pending'), 0)
        self.assert_applied(0)
        self.user_choice(1)
        self.assertEqual(self.word('focal_length_early'), 0)
        self.assertEqual(self.requested(), before)
        self.assertEqual(self.saved_step(), 1)
        self.ui_call('store_saved')
        self.assertEqual(self.saved_step(), 1)
        self.assertNotIn('focal_length', json.loads(self.saved_text()))

    def test_remember_off_ignores_the_saved_step_and_does_not_save_choices(self):
        self.assertEqual(self.load('{"remember_zoom":false,"focal_length":"50mm"}'), 1)
        self.assertEqual(self.word('focal_length_pending'), 0)
        before = self.requested()
        self.ui_call('store_saved')
        self.assertEqual(self.saved_step(), 0)
        self.user_choice(1)
        self.assertEqual(self.requested(), before)
        self.stock_profile_choice(0)
        self.stock_applied_choice(0)
        self.reconcile_focal_length()
        self.assertEqual(self.saved_step(), 0)
        self.assert_applied(0)
        self.assertNotIn('focal_length', json.loads(self.saved_text()))

    def test_choice_before_the_read_wins_and_is_saved(self):
        self.assertEqual(self.load_remembering('{"focal_length":"28mm"}'), 1)
        self.remove_card()
        self.assertEqual(self.word('FM_teleconverter_remember'), 1)
        self.user_choice(0)
        self.assertEqual(self.word('focal_length_early'), 1)
        before = self.requested()
        self.assertEqual(self.load_remembering('{"focal_length":"50mm"}', reload=True), 1)
        self.assertEqual(self.word('focal_length_choice'), 0)
        self.assertEqual(self.word('focal_length_loaded'), 1)
        self.assertEqual(self.word('focal_length_pending'), 1)
        self.ui_call('store_saved')
        self.assertEqual(self.word('focal_length_pending'), 0)
        self.assertEqual(self.requested(), before + 1)
        self.assertEqual(self.saved_step(), 0)
        self.assertNotIn('50mm', self.saved_text())

    def test_choice_between_the_read_and_its_application_wins(self):
        self.assertEqual(self.load_remembering('{"focal_length":"50mm"}'), 1)
        self.assertEqual(self.word('focal_length_pending'), 1)
        self.user_choice(1)
        before = self.requested()
        self.ui_call('store_saved')
        self.assertEqual(self.word('focal_length_choice'), 1)
        self.assertEqual(self.saved_step(), 1)
        self.assertEqual(self.requested(), before + 1)
        self.assertIn('"35mm"', self.saved_text())

    def test_invalid_section_is_kept_until_the_user_chooses(self):
        self.assertEqual(self.load_remembering('{"focal_length":"28mm"}'), 1)
        self.assertLess(self.load('{"focal_length":"OFF"}', reload=True), 0)
        self.assertEqual(self.word('focal_length_unknown'), 1)
        self.assertEqual(self.word('focal_length_loaded'), 1)
        self.assertIn('"OFF"', self.saved_text())
        before = self.requested()
        # A stock write that is not a user choice leaves the section as read.
        self.f.call(self.symbols['focal_length_profile_written'], (SETTING, self.code(0), 0))
        self.assertEqual(self.word('focal_length_unknown'), 1)
        self.assertEqual(self.requested(), before)
        self.user_choice(0)
        self.assertEqual(self.word('focal_length_unknown'), 0)
        self.assertEqual(self.requested(), before + 1)
        self.assertNotIn('OFF', self.saved_text())
        self.user_choice(2)
        self.assertIn('"50mm"', self.saved_text())

    def test_another_cards_value_is_applied_after_a_swap(self):
        self.assertEqual(self.load_remembering('{"focal_length":"35mm"}'), 1)
        self.ui_call('store_saved')
        self.remove_card()
        self.assertEqual(self.load_remembering('{"focal_length":"50mm"}', reload=True), 1)
        self.assertEqual(self.word('focal_length_choice'), 2)
        self.assertEqual(self.word('focal_length_pending'), 1)

    def test_a_card_without_the_section_keeps_the_camera_value(self):
        self.assertEqual(self.load_remembering('{"focal_length":"35mm"}'), 1)
        self.ui_call('store_saved')
        self.remove_card()
        before = self.requested()
        self.assertEqual(self.load('{}', reload=True), 1)
        self.assertEqual(self.word('focal_length_choice'), 1)
        self.assertEqual(self.word('focal_length_pending'), 0)
        self.assertEqual(self.word('FM_teleconverter_remember'), 0)
        self.assertEqual(self.requested(), before)
        self.assertEqual(self.saved_step(), 1)
        self.assertNotIn('focal_length', json.loads(self.saved_text()))

    def test_an_invalid_section_never_reaches_another_card(self):
        self.assertEqual(self.load_remembering('{"focal_length":"28mm"}'), 1)
        self.assertLess(self.load('{"focal_length":"OFF"}', reload=True), 0)
        self.assertIn('"OFF"', self.saved_text())
        self.remove_card()
        self.assertEqual(self.load('{}', reload=True), 1)
        self.assertEqual(self.word('focal_length_unknown'), 0)
        self.assertNotIn('OFF', self.saved_text())
        self.remove_card()
        self.assertEqual(self.load_remembering('{"focal_length":"50mm"}', reload=True), 1)
        self.assertNotIn('OFF', self.saved_text())

    def test_an_invalid_section_on_a_reloaded_card_is_kept(self):
        self.assertEqual(self.load_remembering('{"focal_length":"35mm"}'), 1)
        self.remove_card()
        # The reload's reset decode of {} keeps this card's bytes.
        self.assertLess(self.load('{"focal_length":"wide"}', reload=True), 0)
        self.assertEqual(self.word('focal_length_unknown'), 1)
        self.assertIn('"wide"', self.saved_text())

    def test_a_choice_made_without_a_card_wins_on_the_next_card(self):
        self.assertEqual(self.load_remembering('{"focal_length":"35mm"}'), 1)
        self.ui_call('store_saved')
        self.remove_card()
        self.user_choice(0)
        self.assertEqual(self.word('focal_length_early'), 1)
        before = self.requested()
        self.assertEqual(self.load_remembering('{"focal_length":"50mm"}', reload=True), 1)
        self.assertEqual(self.word('focal_length_choice'), 0)
        self.assertEqual(self.word('focal_length_pending'), 1)
        self.ui_call('store_saved')
        self.assertEqual(self.word('focal_length_pending'), 0)
        self.assertEqual(self.requested(), before + 1)

    def test_a_save_lost_with_the_card_is_not_retried_once_writes_are_refused(self):
        # A removal while on refuses card writes until power-on (fm_cardio.h):
        # the next card's focal length applies and nothing is saved to it.
        self.assertEqual(self.load_remembering('{"focal_length":"35mm"}'), 1)
        self.ui_call('store_saved')
        self.user_choice(2)
        self.assertEqual(self.word('focal_length_choice'), 2)
        self.remove_card()
        self.assertEqual(self.field(LAST_ERROR), -19)
        before = self.requested()
        self.assertEqual(self.load_remembering('{"focal_length":"28mm"}', reload=True), 1)
        self.assertEqual(self.word('focal_length_choice'), 0)
        self.assertEqual(self.word('focal_length_pending'), 1)
        self.assertEqual(self.requested(), before)

    def test_a_completed_save_does_not_override_the_next_card(self):
        self.assertEqual(self.load_remembering('{"focal_length":"35mm"}'), 1)
        self.ui_call('store_saved')
        self.user_choice(2)
        self.save_completes()
        self.remove_card()
        self.assertEqual(self.load_remembering('{"focal_length":"28mm"}', reload=True), 1)
        self.assertEqual(self.word('focal_length_choice'), 0)
        self.assertEqual(self.word('focal_length_pending'), 1)

    def ui_call(self, name):
        # Stock settings require core 0, UI task 1, with IRQs enabled.
        if not self.ui_task:
            self.f.h.stub(self.symbols['dispatch_current_task'], 1, label='UI task identity')
            self.f.h.stub(self.symbols['interface_core_index'], 0, label='UI core identity')
            self.ui_task = True
        return self.f.call(self.symbols[name], cpsr=0x13)

    def stock_profile_choice(self, step):
        # Exercise the hooked stock forwarder, without marking this as input.
        self.f.call(self.symbols['ui_setting_set_current_profile_value_forward'],
                    (SETTING, self.code(step), 0))

    def stock_applied_choice(self, step):
        self.f.call(self.symbols['ui_input_set_super_resolution_zoom_step'], (step,))
        self.f.call(self.symbols['ui_input_set_super_resolution_zoom'], (int(step != 0),))

    def reconcile_focal_length(self, available=True):
        # Isolate the existing hook's choice/application decision. Stock mode
        # availability is covered end to end by the RAW/burst walkthroughs.
        if self.teleconverter_available is None:
            # Register each boundary once; later reconciliations can change
            # availability without registering the same breakpoint again.
            self.f.h.stub(self.symbols['ui_super_resolution_zoom_is_available'],
                          lambda ctx: int(self.teleconverter_available),
                          label='Isolated teleconverter availability boundary')
            self.f.h.stub(self.symbols['setting_value_is_available'], 1,
                          label='Isolated record-mode step availability boundary')
        self.teleconverter_available = available
        self.assertEqual(self.ui_call('focal_length_restore_saved_choice'), int(available))

    def assert_applied(self, step):
        base = self.symbols['ui_input_settings']
        self.assertEqual(self.f.get(base + 0x688), step)
        self.assertEqual(self.f.get(base + 0x67c), int(step != 0))

    def test_stock_write_after_load_never_saves_28mm_over_the_choice(self):
        self.load_remembering('{"focal_length":"35mm"}')
        self.ui_call('store_saved')
        before = self.requested()
        self.stock_profile_choice(0)
        self.stock_applied_choice(0)
        self.assertEqual(self.word('focal_length_choice'), 1)
        self.assertEqual(self.requested(), before)
        self.reconcile_focal_length()
        self.assertEqual(self.saved_step(), 1)
        self.assert_applied(1)
        self.assertIn('"35mm"', self.saved_text())
        self.assertEqual(self.requested(), before)

    def test_profile_restore_after_apply_is_repaired_without_another_load(self):
        # A profile write can precede main. The release link checks every
        # reachable operation, including enrollment on first UI access.
        violations = modtest.load_manifest(self.build)['phase_violations']
        self.assertEqual([path for path in violations
                          if 'focal_length_restore_saved_choice (startup)' in path
                          and (' -> FM_StockSetting' in path or ' -> ui_' in path)], [])

        self.load_remembering('{"focal_length":"35mm"}')
        self.reconcile_focal_length()
        before = self.requested()
        # Run the real tail reset and stock reapplication that bypass the
        # hooked writer. Only the backup read services are outside this call.
        for name in ('ui_backup_read_header', 'ui_backup_read_custom_block'):
            self.f.h.stub(self.symbols[name], 0, label='Isolated backup storage read boundary')
        self.f.call(self.symbols['ui_backup_load_three_images'])
        self.assertEqual(self.saved_step(), 0)
        mode = self.f.get(self.symbols['ui_input_settings'])
        for name in ('ui_apply_available_super_resolution_zoom_value',
                     'ui_apply_available_super_resolution_zoom_step'):
            self.f.call(self.symbols[name], (mode,))
        self.assert_applied(0)
        self.assertEqual(self.word('focal_length_pending'), 0)
        self.reconcile_focal_length()
        self.assertEqual(self.saved_step(), 1)
        self.assert_applied(1)
        self.assertEqual(self.requested(), before)

    def test_early_35mm_is_reapplied_after_stock_clears_it_during_load(self):
        self.load_remembering('{}')
        self.ui_call('store_saved')
        self.remove_card()
        self.user_choice(1)
        self.reconcile_focal_length()
        self.assertEqual(self.word('focal_length_early'), 2)
        self.assertEqual(self.requested(), 0)
        self.stock_profile_choice(0)
        self.stock_applied_choice(0)
        self.load_remembering('{"focal_length":"28mm"}')
        self.assertEqual(self.word('focal_length_pending'), 1)
        self.reconcile_focal_length()
        self.assertEqual(self.saved_step(), 1)
        self.assert_applied(1)
        self.assertIn('"35mm"', self.saved_text())
        self.assertEqual(self.requested(), 1)

    def test_early_35mm_replaces_an_invalid_reloaded_section(self):
        self.load_remembering('{}')
        self.remove_card()
        self.user_choice(1)
        self.stock_profile_choice(0)
        self.assertEqual(self.load('{"focal_length":"OFF"}', reload=True), 1)
        self.reconcile_focal_length()
        self.assert_applied(1)
        self.assertIn('"35mm"', self.saved_text())
        self.assertEqual(self.word('focal_length_unknown'), 0)

    def test_reconcile_repairs_a_stale_nonzero_step_and_the_on_flag(self):
        self.load_remembering('{"focal_length":"35mm"}')
        self.stock_applied_choice(2)
        self.reconcile_focal_length()
        self.assert_applied(1)
        self.f.call(self.symbols['ui_input_set_super_resolution_zoom'], (0,))
        self.reconcile_focal_length()
        self.assert_applied(1)

    def test_unavailable_mode_keeps_choice_without_applying_it(self):
        self.load_remembering('{"focal_length":"35mm"}')
        self.stock_applied_choice(0)
        self.reconcile_focal_length(available=False)
        self.assertEqual(self.saved_step(), 1)
        self.assert_applied(0)
        self.reconcile_focal_length()
        self.assert_applied(1)

        # Reloading 28mm while unavailable must replace that saved 35mm
        # without changing the live input. The next reconciliation applies it.
        self.assertEqual(self.load_remembering('{"focal_length":"28mm"}', reload=True), 1)
        # Idle REC with the teleconverter disabled by the shooting mode.
        self.f.put(self.symbols['frame_policy'] + 0xce08, 3)
        self.f.h.write(self.symbols['record_transition_state'] + 0x30, struct.pack('<H', 0))
        self.f.h.write(self.symbols['ui_current_operation_status'] + 2 * 70, struct.pack('<H', 4))
        self.teleconverter_available = False
        self.ui_call('apply_saved')
        self.assertEqual(self.saved_step(), 0)
        self.assertEqual(self.word('focal_length_pending'), 0)
        self.assertEqual(self.word('focal_length_restore_status'), 2)
        self.assert_applied(1)
        self.reconcile_focal_length()
        self.assert_applied(0)

    def test_explicit_28mm_and_shooting_reset_still_replace_35mm(self):
        self.load_remembering('{"focal_length":"35mm"}')
        self.ui_call('store_saved')
        self.user_choice(0)
        self.stock_applied_choice(1)
        self.reconcile_focal_length()
        self.assertEqual(self.word('focal_length_choice'), 0)
        self.assert_applied(0)
        self.assertNotIn('35mm', self.saved_text())
        self.user_choice(1)
        # The reset's setting 0x14 call is now also marked as user input.
        self.f.call(self.symbols['focal_length_user_choice'],
                    (SETTING, 0x1affffff, 0))
        self.reconcile_focal_length()
        self.assertEqual(self.word('focal_length_choice'), 0)
        self.assert_applied(0)

    def test_oversized_invalid_section_does_not_restore_an_invalid_step(self):
        self.assertEqual(self.load_remembering('{"focal_length":"28mm"}'), 1)
        self.assertLess(self.load('{"focal_length":"OFF","padding":"' + 'x' * 512 + '"}', reload=True), 0)
        before = self.saved_step()
        self.ui_call('store_saved')
        self.assertEqual(self.saved_step(), before)


if __name__ == '__main__':
    unittest.main()
