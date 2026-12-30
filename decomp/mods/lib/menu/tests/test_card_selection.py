"""Presentation-only stock card selection, without camera access.

Real stock report, UI screen-command switch, playback mapper and SOUND SET-UP
handler run in FirmwareHarness. The raster, asynchronous queue and parameter
bank are explicit boundaries; full-board pixels/animation remain a later gate.
"""
from hashlib import sha256
import json
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests import shared_words
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from fujimod.emulator.registers import GENERAL, NAMES

SAVED = tuple(name for name, register in NAMES.items() if register in GENERAL[4:12])
SLOTS = tuple((base + 0xf04, base + 0x1604)
              for base in (0xc9bef0, 0xc9d5fc, 0xbe0a00, 0xd08358))


class CardSelectionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.out = LIB / 'out/card-selection/unit'
        cls.build = modtest.runtime(LIB / 'tests/card-selection')
        cls.manifest = json.loads((cls.build / 'manifest.json').read_text())
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        payloads = []
        for region in self.manifest['regions']:
            data = (self.build / region['file']).read_bytes()
            self.assertEqual(sha256(data).hexdigest(), region['sha256'])
            payloads.append((int(region['address'], 16), data))
        self.h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5', 'overlay48'),
            ram_fixture=((0xc90900, bytes(0x136c)),), payloads=payloads,
            patches=shared_words.patches(self.manifest['words'], ('kernel0', 'section4', 'section5', 'overlay48')))
        self.results, self.writes, self.commands, self.posts, self.draws, self.visibility = [], [], [], [], [], []
        self.h.stub(0x106b530, lambda c: self.commands.append(c.arg(0)) or 0,
                    label='declared UI deferred command queue')
        self.h.stub(0x10dff5c, lambda c: self.posts.append(tuple(c.arg(i) for i in (0, 1, 3))) or 0,
                    label='declared asynchronous buffered overlay queue')
        self.h.stub(0x19cf6f4, lambda c: self.visibility.append(c.arg(0)) or 0,
                    label='declared overlay resource-visibility task boundary')
        self.h.stub(0x10dfbf0, 0, label='declared overlay parameter-bank snapshot boundary')
        self.h.stub(0x19e95d8, lambda c: self.draws.append((c.arg(0), c.arg(1))) or 0,
                    label='declared stock generic card raster boundary')
        self.call('card_selection_init')
        self.assertEqual(self.get(self.symbols['card_selection_init_status']), 0)
        self.put(0xcbd3e0, 3)  # ordinary REC UI mode for root return

    def tearDown(self):
        self.out.mkdir(parents=True, exist_ok=True)

    def put(self, address, value):
        self.h.write(address, struct.pack('<I', value))
        self.writes.append(dict(address=hex(address), word=hex(value)))

    def get(self, address):
        return int.from_bytes(self.h.read(address, 4), 'little')

    def call(self, target, *args):
        self.h.board.native.memory_watch_begin(SLOTS, limit=100_000)
        try:
            result = self.h.call(self.symbols.get(target, target), args, max_instructions=200_000,
                record_stores=True, coverage=True, registers={n: 0x12345678 for n in SAVED})
            probe = self.h.board.native.memory_watch_state()
        finally:
            self.h.board.native.memory_watch_end()
        result['custom_slot_probe'] = probe
        self.results.append(result)
        self.assertTrue(result['returned'], result.get('failure'))
        self.assertIsNone(result['failure'])
        self.assertIsNone(probe.get('violation'))
        self.assertEqual([r for r in probe['records'] if r['source'].startswith('cpu-')], [])
        for name in SAVED:
            self.assertEqual(result['registers'][name], 0x12345678)
        return result['return_value']

    def select(self, node):
        self.put(0xc90900, node)
        self.put(0xc90908, 0)

    def request(self, node, expected):
        self.select(node)
        self.commands.clear()
        self.call('x70_menu_cards_request')
        self.assertEqual(self.commands, [expected])

    def test_only_new_selection_and_draw_words_no_packet_hooks(self):
        words = {int(w['address'], 16): w for w in self.manifest['words']}
        self.assertEqual(int(words[0x10714ec]['old'], 16), 0xebe0bf5e)
        self.assertEqual(int(words[0x1b46344]['old'], 16), 0x19ed14c)
        for address in (0x10e1710, 0x10dff50, 0x19ed72c):
            self.assertNotIn(address, words)
        self.assertFalse(any(w['kind'] == 'override' for w in words.values()))

    def test_stock_c1_selection_stays_stock(self):
        self.request(0xa97524, 0x137)
        self.call(0x10e0140, 0x137, 0)
        self.assertEqual(self.posts[-1], (0x4116, 0, 1))
        self.assertEqual(self.visibility, [0x116])

    def test_stock_button_dial_selection_and_draw_stay_stock(self):
        self.request(0xa9de9c, 0x410)
        self.call(0x10e0140, 0x410, 0)
        self.assertEqual(self.posts[-1], (0x4188, 0, 1))
        self.call('x70_menu_cards_draw')
        self.assertEqual(self.draws, [(0x4c, 0)])

    def test_mod_card_selects_stock_command_without_mutating_index(self):
        node = self.symbols['card_selection_page']
        self.request(node, 0x410)
        self.assertEqual(self.get(node), 0xa1)
        self.assertEqual(self.get(0xc90900), node)
        self.assertEqual(self.call(0x8a126c), 0xa1)
        self.call(0x10e0140, self.commands[-1], 0)
        self.assertEqual(self.posts[-1], (0x4188, 0, 1))
        self.call('x70_menu_cards_draw')
        self.assertEqual(self.draws, [(0xa1, 0)])
        self.assertNotIn(0x116, self.visibility)

    def test_popup_uses_its_card_screen_and_real_page_index(self):
        node = self.symbols['card_selection_options']
        self.request(node, 0x410)
        self.assertEqual(self.call(0x8a126c), 0xa1)
        self.call('x70_menu_cards_draw')
        self.assertEqual(self.draws, [(0xa1, 0)])

    def test_stock_restored_menu_replays_card_without_rewriting_packet(self):
        self.select(self.symbols['card_selection_page'])
        self.put(0x18d0c98 + 0x28, 0x4188)
        self.call(0x10e0140, 0x509, 0)
        self.assertEqual(self.posts[-1], (0x4188, 0, 1))
        self.assertEqual(self.visibility, [0x188])

    def test_foreign_node_keeps_its_own_selection(self):
        node = self.h.alloc(0x24, data=struct.pack('<5I', 0xa1, 0, 0x7000, 6, 0) + bytes(16))
        self.select(node)
        self.assertEqual(self.call('x70_menu_cards_select_index'), 0xa1)
        self.assertEqual(self.call('x70_menu_cards_index'), 0xffffffff)

    def test_root_return_selects_native_shooting_screen(self):
        self.request(0xa9cc2c, 0x400)
        self.call(0x10e0140, 0x400, 0)
        self.assertEqual(self.posts[-1], (0x40e3, 0, 1))


if __name__ == '__main__':
    unittest.main()
