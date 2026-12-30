"""Original profile caller, declared resource getters, and observed builder ABI.

The full capture trace separately executes the original builder and ISP stage.
"""
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[6]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness


class RenderingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(Path(__file__).with_name('fixture'))
        cls.manifest = modtest.load_manifest(cls.build)
        cls.symbols = {s['name']: int(s['address'], 16) for s in cls.manifest['symbols']}
        cls.site = next(w for w in cls.manifest['words'] if int(w['address'], 16) == 0x119b224)
        assert int(cls.site['old'], 16) == 0xeb00d12e, cls.site

    def setUp(self):
        self.h = FirmwareHarness(firmware='x70-110', sections=('section4', 'section5'), ram_fixture=(),
            payloads=[(int(r['address'], 16), (self.build / r['file']).read_bytes())
                      for r in self.manifest['regions']],
            patches=[(0x119b224, struct.pack('<I', int(self.site['new'], 16)))])
        self.capture = self.h.alloc(0x3000, align=32)
        self.resources = self.h.alloc(0x40, align=32)
        self.slots = {index: self.h.alloc(0x100, align=32) for index in (2, 3, 4, 5, 7, 8, 9, 10, 11)}
        getters = {2: 0x11d0b14, 3: 0x11d0d18, 4: 0x11d0e38, 5: 0x11d0f58,
                   7: 0x11d1194, 8: 0x11d12b4, 9: 0x11d13e0, 10: 0x11d1510, 11: 0x11d1640}
        for index, address in getters.items():
            def getter(context, index=index):
                self.assertEqual(context.arg(0), self.resources)
                return self.slots[index]
            self.h.stub(address, getter, label=f'Declared live resource slot {index}')
        self.observations = []
        def builder(context):
            args = [context.arg(index) for index in range(14)]
            self.observations.append((args, self.h.read(args[8], 28) if args[8] else None))
            return 0
        self.h.stub(0x11cf6e4, builder, label='Observe complete native builder ABI; no ISP executed in this isolated check')
        self.h.write(0x1818d68, struct.pack('<I', 1))
        self.h.write(self.resources + 0x28, struct.pack('<I', 0x123))
        self.h.write(self.slots[11] + 0x48, struct.pack('<I', 0x456))

    def tearDown(self):
        self.h.board.close()

    def call(self, name, *args):
        address = name if isinstance(name, int) else self.symbols[name]
        result = self.h.call(address, args, max_instructions=200000)
        self.assertTrue(result['returned'], result['failure'])
        self.assertIsNone(result['failure'])
        value = result['return_value']
        return value if value < 0x80000000 else value - 0x100000000

    def populate(self, data, operation=1):
        self.h.write(self.slots[8], data)
        self.call(0x119b13c, self.capture, self.resources, 0x987, operation)
        self.assertEqual(self.h.read(self.slots[8], 28), data)
        args, observed = self.observations[-1]
        self.assertEqual(args[:8], [self.capture, operation, 1, self.slots[2], self.slots[3],
                                   self.slots[4], self.slots[5], self.slots[7]])
        self.assertEqual(args[9:], [self.slots[9], self.slots[11], 0x17fdad4, self.slots[10], 0x123])
        self.assertEqual(self.h.read(self.capture + 0xa60, 2), struct.pack('<H', 0x456))
        return args[8], observed

    def test_inactive_original_caller_preserves_all_fourteen_arguments(self):
        data = bytes(range(28))
        self.assertEqual(self.populate(data, operation=3), (self.slots[8], data))

    def test_retained_profile_survives_changed_source_and_resets_for_next_sequence(self):
        first, second = bytes(range(28)), bytes(reversed(range(28)))
        self.assertEqual(self.call('rendering_fixture_begin', 17), 0)
        self.assertEqual(self.call('rendering_fixture_ready', 17), 0)
        pointer, observed = self.populate(first)
        self.assertNotEqual(pointer, self.slots[8])
        self.assertEqual(observed, first)
        self.assertEqual(self.call('rendering_fixture_ready', 17), 1)
        self.assertEqual(self.populate(second), (pointer, first))
        self.assertEqual(self.call('rendering_fixture_end', 17), 0)
        self.assertEqual(self.populate(second), (self.slots[8], second))
        self.assertEqual(self.call('rendering_fixture_begin', 18), 0)
        self.assertEqual(self.call('rendering_fixture_ready', 18), 0)
        self.assertEqual(self.populate(second)[1], second)

    def test_stale_owner_cannot_replace_or_release_an_active_sequence(self):
        self.assertEqual(self.call('rendering_fixture_begin', 0), -22)
        self.assertEqual(self.call('rendering_fixture_begin', 17), 0)
        self.assertEqual(self.call('rendering_fixture_begin', 18), -16)
        self.assertEqual(self.call('rendering_fixture_end', 18), -116)
        self.assertEqual(self.call('rendering_fixture_ready', 18), -116)
        self.assertEqual(self.call('rendering_fixture_ready', 17), 0)
        self.assertEqual(self.call('rendering_fixture_end', 17), 0)
        self.assertEqual(self.call('rendering_fixture_end', 17), -116)


if __name__ == '__main__':
    unittest.main()
