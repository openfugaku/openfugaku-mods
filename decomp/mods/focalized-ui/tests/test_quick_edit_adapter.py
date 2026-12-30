"""ARM regression for Q slot nodes rebound to registered assignment IDs."""
import ctypes
from pathlib import Path
import json
import struct
import unittest

from elftools.elf.elffile import ELFFile

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from tools.focalized_ui.model import Row


class QuickEditAdapterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(MOD / 'tests/quick-edit-adapter-probe')
        cls.manifest = json.loads((cls.build / 'manifest.json').read_text())
        assert 'quick-edit-adapter-probe' in {m['name'] for m in cls.manifest['mods']}, cls.manifest['availability']
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in
                           ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        self.h = FirmwareHarness(firmware='x70-110',
            sections=('kernel0', 'section4', 'section5', 'overlay48'), ram_fixture=(),
            payloads=tuple((int(r['address'], 16), (self.build / r['file']).read_bytes())
                           for r in self.manifest['regions']))
        self.addCleanup(self.h.board.close)
        self.applied = []
        self.saved = {0x7000 + slot: 1 for slot in range(16)}
        self.h.stub(self.symbols['ui_setting_current_value'],
                    lambda c: self.saved.get(c.arg(0), 0x7ffffffe),
                    label='registered Q assignment current boundary, one private ID per slot')
        self.h.stub(self.symbols['ui_setting_availability'], 0,
                    label='available Q assignment choices fixture')

        def apply(c):
            self.applied.append((c.arg(0), c.arg(1)))
            self.saved[c.arg(0)] = c.arg(1)
            return 0
        self.h.stub(self.symbols['ui_apply_setting'], apply,
                    label='registered Q assignment apply boundary records ID and key')
        self.h.stub(self.symbols['ui_input_swap_state'], 0,
                    label='native input-state publication boundary')
        self.captions = {0x601: b'ISO', 0x37b: b'COLOR TEMPERATURE',
                         0x701: b'COMPACT ISO', 0x702: b'REGISTERED FUNCTION',
                         0x703: '\uf1c4'.encode(), 0x704: b'RECIPES',
                         0x705: b'ASPECT RATIO', 0x605: b'SELECT CUSTOM SETTING',
                         0x300000: b'\x01'}
        pointers = {key: self.h.alloc(len(value) + 1, data=value + b'\0')
                    for key, value in self.captions.items()}
        empty = self.h.alloc(1, data=b'\0')
        self.h.stub(self.symbols['x70_action_resource_caption'],
                    lambda c: empty if c.arg(0) == 0x703 and c.arg(1) else pointers.get(c.arg(0), empty),
                    label='caption resources: native text and registered icon/name split')
        self.h.stub(self.symbols['x70_action_resource_artwork'],
                    lambda c: 0xf2b5 if c.arg(0) in (0x601, 0x604) else
                    0xf1c4 if c.arg(0) == 0x703 else c.arg(0) if c.arg(0) >= 0xf000 else 0,
                    label='native ISO icon resource and registered glyph resource')
        self.h.stub(self.symbols['x70_bitmap_resource'],
                    lambda c: c.arg(0) if c.arg(0) == 0x300000 else 0,
                    label='declaration-backed GVFF resource boundary')
        for name, value in [('ov48b_bitmap_kind', 2), ('ov48b_bitmap_width', 40),
                            ('ov48b_bitmap_height', 30)]:
            self.h.stub(self.symbols[name],
                        lambda c, value=value: value if c.arg(0) == 0x300000 else 0,
                        label='checked native getters for declaration-backed GVFF')

        self.h.stub(self.symbols['x70_qfn_native_q_assignment_binding'],
                    lambda c: self.symbols['probe_binding'] if c.arg(1) == 0 else 0,
                    label='assignment declaration lookup boundary: key 0 is an enrolled declaration')
        self.h.stub(self.symbols['x70_qfn_native_choice_count'], 0,
                    label='qfn_native.c choice count: zero asks the reader to scan the terminator')

        # These live nodes preserve native screen indices but have private IDs,
        # exactly as qfn_native.c binds the full image's sixteen Q slots.
        self.keys = [0, 1, 0x4000, 0x4001, 0x4002, 0x4003]
        values = [word for key in self.keys for word in (key, 0)] + [0x7ffffffe, 0]
        choices = self.h.alloc(len(values)*4, data=struct.pack('<14I', *values))
        records = self.h.alloc(192, data=struct.pack('<48I',
            0x605, 0x605, 0, 0, 0xff000604, 0, 0, 0,
            0x601, 0x701, 0, 0, 0xff0005fa, 0, 0, 0,
            0xf191, 0x702, 0, 0, 0, 0, 0, 0,
            0, 0x703, 0, 0, 0x703, 0, 0, 0,
            0x604, 0x703, 0, 0, 0xff0005ee, 0, 0, 0,
            0x300000, 0x705, 0, 0, 0x300000, 0, 0, 0))
        self.nodes = [self.h.alloc(32, data=struct.pack('<8I',
            0x6a + slot, 0, 0x7000 + slot, 6, 0, 0, choices, records)) for slot in range(16)]
        self.h.stub(self.symbols['x70_qfn_native_q_slot'],
                    lambda c: self.nodes[c.arg(0)] if c.arg(0) < 16 else 0,
                    label='qfn_native.c Q slots bound to registered assignment nodes')

    def call(self, name, *args):
        result = self.h.call(self.symbols[name], args, max_instructions=200_000)
        self.assertTrue(result['returned'], result.get('failure'))
        return result['return_value']

    def test_rebound_slots_keep_live_choices_current_apply_and_artwork(self):
        out = self.h.alloc(ctypes.sizeof(Row), data=bytes(ctypes.sizeof(Row)))
        self.assertEqual(self.call('x70_vectors_measure', 0x300000, 36, out), 0)
        # A 40x30 vector at height 36 spans 48 overlay units, or 54 LCD pixels.
        self.assertEqual(struct.unpack('<I', self.h.read(out, 4))[0], 54)
        self.assertEqual(self.call('x70_vectors_measure', 0x300001, 36, out), 0xffffffff)
        for slot in range(16):
            for key, resource, glyph in [(0, 0x704, 0xf191), (1, 0x601, 0xff0005fa),
                                         (0x4000, 0x702, 0xf191), (0x4001, 0x37b, 0xf1c4),
                                         (0x4002, 0x37b, 0xf1c4), (0x4003, 0x705, 0x300000)]:
                self.assertEqual(self.call('probe_apply', slot, key), 1)
                self.assertEqual(self.applied[-1], (0x7000 + slot, key))
                self.assertEqual(self.call('probe_current', slot), key)
                self.assertEqual(self.call('probe_slot_row', slot, out), 1)
                row = Row.from_buffer_copy(self.h.read(out, ctypes.sizeof(Row)))
                self.assertEqual(row.label.utf8, self.captions[resource])
                self.assertEqual(self.call('probe_artwork', out), glyph)
                self.assertEqual(self.call('probe_option', slot, key, out), 1)
                option = Row.from_buffer_copy(self.h.read(out, ctypes.sizeof(Row)))
                self.assertEqual(option.label.utf8, self.captions[resource])
                self.assertEqual(self.call('probe_artwork', out), glyph)

    def test_only_bound_q_slot_nodes_are_adapted(self):
        out = self.h.alloc(ctypes.sizeof(Row), data=bytes(ctypes.sizeof(Row)))
        self.assertEqual(self.call('probe_slot_row', 16, out), 0)
        self.assertEqual(self.call('probe_apply', 16, 1), 0)
