"""Compiled continuation chain, including nesting; explicit stock raster stub."""
from pathlib import Path
import struct
import unittest

LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source


class StockDisplayTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB/'tests/fixture')
        cls.manifest = modtest.load_manifest(cls.build)
        elf = modtest.mod.read_elf((cls.build/'mods.elf').read_bytes())
        cls.symbols = {name: entry['value'] for name, entry in elf['symbols'].items()}

    def test_adapters_compose_without_changing_caller_and_nested_draw_restarts(self):
        payloads = [(int(r['address'], 0), (self.build/r['file']).read_bytes())
                    for r in self.manifest['regions']]
        h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('section4', 'section5', 'overlay48'), payloads=payloads, ram_fixture=())
        seen = []
        def raster(context):
            seen.append(context.u32(context.arg(0)))
            return 0
        h.stub(self.symbols['FM_StockDisplay_stock'], raster,
               label='Explicit stock raster boundary; test covers compiled adapter dispatch')
        for source, expected in ((11, [13]), (5, [5]), (20, [13, 20])):
            seen.clear()
            pointer = h.alloc(4, data=struct.pack('<I', source))
            result = h.call(self.symbols['FM_StockDisplay_draw'], (pointer,))
            self.assertIsNone(result['failure'])
            self.assertTrue(result['returned'])
            self.assertEqual(seen, expected)
            self.assertEqual(h.read(pointer, 4), struct.pack('<I', source))

    def test_chain_adds_no_stack(self):
        # UILIB's 4 KiB stack is guarded by stock (STABILITY-AUDIT-20261106
        # R2): the chain itself must not hold a frame under the filters or
        # under the stock draw. The first filter runs at the hook's stack
        # pointer and stock at the last filter's continue call's.
        payloads = [(int(r['address'], 0), (self.build/r['file']).read_bytes())
                    for r in self.manifest['regions']]
        h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('section4', 'section5', 'overlay48'), payloads=payloads, ram_fixture=())
        sp = {}
        def mark(name):
            def handler(context):
                sp.setdefault(name, []).append(context.reg('sp'))
            return handler
        h.observe(self.symbols['FM_StockDisplay_draw'], mark('draw'), label='Hook entry stack pointer')
        first = struct.unpack('<I', h.read(self.symbols['__x70_stock_display_filters_start'], 4))[0]
        h.observe(first, mark('first'), label='First filter entry stack pointer')
        h.observe(self.symbols['FM_StockDisplay_next'], mark('next'), label='Continue entry stack pointer')
        def raster(context):
            sp.setdefault('stock', []).append(context.reg('sp'))
            return 0
        h.stub(self.symbols['FM_StockDisplay_stock'], raster,
               label='Explicit stock raster boundary; test covers the chain stack')
        pointer = h.alloc(4, data=struct.pack('<I', 5))
        result = h.call(self.symbols['FM_StockDisplay_draw'], (pointer,))
        self.assertIsNone(result['failure'])
        self.assertTrue(result['returned'])
        self.assertEqual(sp['first'], sp['draw'])
        self.assertEqual(len(sp['stock']), 1)
        self.assertEqual(sp['stock'][0], sp['next'][-1])


if __name__ == '__main__':
    unittest.main()
