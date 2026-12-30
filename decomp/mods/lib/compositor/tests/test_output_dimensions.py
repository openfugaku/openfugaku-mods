"""The compositor bounds its canvas by the selected stock output size."""
import struct
import unittest

from decomp.mods.lib.compositor.tests import test_compositor as base


class OutputDimensionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build, cls.manifest, cls.symbols = base.build_client()

    setUp = base.CompositorTests.setUp
    call = base.CompositorTests.call

    def set_output_dimensions(self, width, height):
        self.h.write(self.input + 0x234, struct.pack('<2I', width, height))

    def test_open_reads_the_active_stock_dimensions_before_accepting_canvas(self):
        self.set_output_dimensions(0, 480)
        self.assertEqual(self.call('x70_compositor_open', 1, 1, 0, 0), 0xffffffff)
        self.set_output_dimensions(720, 0)
        self.assertEqual(self.call('x70_compositor_open', 1, 1, 0, 0), 0xffffffff)
        self.set_output_dimensions(641, 359)
        reply = self.h.alloc(8)
        self.assertEqual(self.call('display_read_output_dimensions', 1, reply, reply + 4), 0)
        self.assertEqual(self.h.read(reply, 8), struct.pack('<2I', 641, 359))

        self.assertEqual(self.call('x70_compositor_open', 642, 359, 0, 0), 0xffffffff)
        self.assertEqual(self.call('x70_compositor_open', 641, 360, 0, 0), 0xffffffff)
        self.assertEqual(self.subscriptions, [])
        self.assertEqual(self.call('x70_compositor_open', 641, 359, 0, 0), 0)

    def test_open_has_no_fixed_engine_panel_ceiling(self):
        self.set_output_dimensions(2048, 1200)
        self.assertEqual(self.call('x70_compositor_open', 2048, 1200, 0, 0), 0)


if __name__ == '__main__':
    unittest.main()
