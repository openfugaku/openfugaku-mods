"""Virtual custom-setting opener rows stay virtual during a card slide.

The stock value adapter's request contains a CHILD KEY. The conformance
fixture replaces only C1/key 0 and C7/key 6; the latter occupies row 1.
No raster, scanner, camera or USB claims follow from these routine checks.
"""
import json
import struct
import unittest
from elftools.elf.elffile import ELFFile
from . import test_pages as base
from .test_card_selection import SLOTS


class CardValuesTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = base.modtest.runtime(base.LIB / 'tests/card-values')
        cls.manifest = json.loads((cls.build / 'manifest.json').read_text())
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols = {s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    setUp = base.PagesTests.setUp
    call = base.PagesTests.call
    put = base.PagesTests.put
    get = base.PagesTests.get
    node = base.PagesTests.node
    resource_text = base.PagesTests.resource_text

    def init(self):
        for init in self.manifest['inits']:
            if init['stage'] == 'early':
                self.call(int(init['address'], 16))
        self.put(0xc91c68, 1)

    def value(self, setting, key):
        request = self.h.alloc(64, data=struct.pack('<3I', 0x28, setting, key) + bytes(52))
        return self.call('x70_menu_custom_value', request)

    def card(self, opener='cv_seventh'):
        self.init()
        self.put(0xc90900, 0xa8e65c)
        self.assertEqual(self.call('x70_menu_internal_prepare_open', self.symbols[opener]), 1)
        self.put(0xc90900, self.node('cf_card'))

    def test_native_card_value_uses_automatic_id_context_and_permanent_resource(self):
        self.card()
        page = self.node('cf_card')
        node = self.node('cv_readonly')
        setting = self.get(node + 8)
        self.assertGreaterEqual(setting, 0x7000)
        self.assertLess(setting, 0x7100)
        self.assertNotEqual(setting, 0x785)
        resource = self.call('x70_menu_cards_value_resource', self.get(page), setting, 0, 0)
        self.assertEqual(self.resource_text(resource), b'C7 VALUE')
        self.assertEqual(self.call('x70_menu_cards_value_resource', self.get(page), setting, 0, 0), resource)
        self.assertEqual(self.get(self.get(node + 0x1c)), 0)
        children = self.get(page + 0x18)
        self.assertEqual(self.get(children + 4), self.node('cv_action'))
        self.assertEqual(self.get(children + 8 + 4), node)
        self.assertEqual(self.get(children + 16 + 4), self.node('cv_choice'))
        action_children = self.get(self.node('cv_action') + 0x18)
        self.assertEqual(self.get(action_children), 0x7ffffffe)
        self.assertEqual(self.get(action_children + 4), 0)
        words = {int(w['address'], 16):w for w in self.manifest['words']}
        self.assertEqual(int(words[0x19fc258]['old'], 16), 0xebd579e4)
        self.assertNotIn(0x19fc560, words)

    def test_native_choice_value_and_popup_names_keep_word_zero_empty(self):
        self.card()
        page = self.node('cf_card')
        node = self.node('cv_choice')
        setting = self.get(node + 8)
        resource = self.call('x70_menu_cards_value_resource', self.get(page), setting, 1, 0)
        self.assertEqual(self.resource_text(resource), b'ON')
        records = self.get(node + 0x1c)
        self.assertEqual([self.get(records + i * 32) for i in range(3)], [0, 0, 0])
        popup = self.call('x70_menu_cards_value_resource', self.get(page), setting, 1, 1)
        self.assertEqual(self.resource_text(popup), b'ON')
        self.put(0xc90900, node)
        self.assertEqual(self.call('x70_menu_cards_value_resource', self.get(page), setting, 1, 0), 0)

    def test_native_value_resource_callback_is_fresh_without_record_rewrite(self):
        self.card()
        page = self.node('cf_card')
        node = self.node('cv_readonly')
        args = (self.get(page), self.get(node + 8), 0, 0)
        text = self.call('x70_menu_cards_value_resource', *args)
        for resource in (0x523, 0x524):
            self.call('cv_set_resource', resource)
            self.assertEqual(self.call('x70_menu_cards_value_resource', *args), resource)
            self.assertEqual(self.get(self.get(node + 0x1c)), 0)
        self.call('cv_set_resource', 0)
        self.assertEqual(self.call('x70_menu_cards_value_resource', *args), text)

    def test_real_native_card_value_call_uses_accessor_without_slot_reads(self):
        self.card()
        page = self.node('cf_card')
        setting = self.get(self.node('cv_readonly') + 8)
        expected = self.call('x70_menu_cards_value_resource', self.get(page), setting, 0, 0)
        # Execute the stock caller's actual argument loads and verified BL.
        # Its frame/locals are explicit DriverHarness scratch, not code patches.
        frame = self.h.alloc(0x200, data=bytes(0x200)) + 0x180
        self.put(frame - 0x7c, setting)
        self.put(frame - 0x74, 0)
        self.h.stop_at(0x19fc25c, label='native card value resource returned before item/caption construction')
        self.h.board.native.memory_watch_begin(SLOTS, limit=100_000)
        try:
            result = self.h.call(0x19fc248, (), max_instructions=100_000,
                registers={'r5': self.get(page), 'r11': frame}, record_stores=True, coverage=True)
            probe = self.h.board.native.memory_watch_state()
        finally:
            self.h.board.native.memory_watch_end()
        result['custom_slot_probe'] = probe
        self.results.append(result)
        self.assertIsNone(result['failure'])
        self.assertEqual(result['stop']['pc'], 0x19fc25c)
        self.assertEqual(result['registers']['r0'], expected)
        self.assertIn(0x19fc258, result['executed'])
        self.assertIn(self.symbols['x70_menu_cards_value_resource'], result['executed'])
        self.assertIsNone(probe.get('violation'))
        self.assertEqual([r for r in probe['records'] if r['source'].startswith('cpu-')], [])

    def test_all_edit_slot_keys_resolve_their_declared_rows(self):
        self.init()
        self.put(0xc90900, 0xa8e65c)
        for key in range(7):
            self.assertEqual(self.value(0x27, key), 1)
        children = self.get(0xa8e65c + 0x18)
        self.assertEqual([self.get(children + index * 8) for index in range(8)],
                         list(range(7)) + [0x7ffffffe])
        records = self.get(0xa8e65c + 0x1c)
        stock_records = self.symbols['ui_edit_custom_setting_records']
        mod_record = struct.unpack('<8I', self.h.read(records + 6 * 32, 32))
        stock_record = struct.unpack('<8I', self.h.read(stock_records + 6 * 32, 32))
        self.assertNotEqual(mod_record[0], 0)
        self.assertEqual(mod_record[0], mod_record[1])
        self.assertEqual(mod_record[2:], stock_record[2:])

    def test_cached_opener_rows_remain_mod_owned_after_card_descent(self):
        self.init()
        self.put(0xc90900, self.node('cf_card'))
        for key in range(7):
            self.assertEqual(self.value(0x27, key), 1)

    def test_unregistered_setting_and_non_rec_mode_pass_through(self):
        self.init()
        self.put(0xc90900, self.node('cf_card'))
        self.assertEqual(self.value(0x28, 0), 0xffffffff)
        self.put(0xcbd3e0, 5)
        self.assertEqual(self.value(0x27, 0), 0xffffffff)

    def stock_value_probe(self, key):
        # Stock shooting/parent-popup request, and the actual verified
        # thunk's rejoin after its custom-film read/draw block.
        resume = 0x1a0d920 + 0x13c0
        if not getattr(self, 'stock_value_stop_installed', False):
            self.h.stop_at(resume, label='stock value adapter rejoin after custom-film block')
            self.stock_value_stop_installed = True
        request = self.h.alloc(64, data=struct.pack('<3I', 1, 0x27, key) + bytes(52))
        self.h.board.native.memory_watch_begin(SLOTS, limit=100_000)
        try:
            result = self.h.call(0x1a0d920, (request,), max_instructions=50_000,
                                 record_stores=True, coverage=True)
            probe = self.h.board.native.memory_watch_state()
        finally:
            self.h.board.native.memory_watch_end()
        result['custom_slot_probe'] = probe
        self.results.append(result)
        self.assertIsNone(result['failure'])
        self.assertEqual(result['stop']['pc'], resume)
        self.assertIsNone(probe.get('violation'))
        return result, probe

    def test_real_stock_value_thunk_skips_slot_reads_during_transition(self):
        self.init()
        self.put(0xc90900, self.node('cf_card'))
        for key in range(7):
            result, probe = self.stock_value_probe(key)
            self.assertEqual(result['registers']['r4'], 1)
            self.assertIn(self.symbols['x70_menu_custom_value'], result['executed'])
            self.assertNotIn(0x8a6980, result['executed'])
            self.assertEqual([r for r in probe['records'] if r['source'].startswith('cpu-')], [])

    def test_real_middle_edit_slot_stays_mod_owned_after_card_descent(self):
        self.init()
        self.put(0xc90900, self.node('cf_card'))
        result, probe = self.stock_value_probe(1)
        self.assertEqual(result['registers']['r4'], 1)
        self.assertIn(self.symbols['x70_menu_custom_value'], result['executed'])
        self.assertNotIn(0x8a6980, result['executed'])
        self.assertEqual([r for r in probe['records'] if r['source'].startswith('cpu-')], [])


if __name__ == '__main__':
    unittest.main()
