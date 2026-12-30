"""The IMAGE SIZE value text replaces, never appends to, its buffer, on ARM."""
from pathlib import Path
import struct
import unittest

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture

STOCK = 0x1a21f28  # ov48_format_image_size_text


class ImageSizeTextTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.shared('x70-release')

    def format(self, build):
        """Text after three calls into a stale buffer, with or without the mod."""
        f = NativeFixture(build, extra_sections=('overlay4a', 'overlay4b'))
        symbols = modtest.mod.build.read_symbols('app')
        ui = f.h.alloc(0x800)
        f.put(symbols['ov48_ui'], ui)
        f.put(ui + 0x58, 1)  # size M
        f.put(symbols['ui_input_settings'] + 0x68, 1)  # native 3:2
        buffer = f.h.alloc(256)
        f.h.write(buffer, b'stale text' + bytes(246))
        for _ in range(3):
            f.call(STOCK, (5, buffer))  # the override redirects this entry
        raw = f.h.read(buffer, 256)
        return raw[:raw.index(0)]

    def test_repeated_formatting_matches_stock_and_fits_the_buffer(self):
        stock, mod = self.format(None), self.format(self.build)
        self.assertTrue(stock.startswith(b'3456x2304('), stock)
        self.assertEqual(mod, stock)
        self.assertLess(len(mod), 64)


if __name__ == '__main__':
    unittest.main()
