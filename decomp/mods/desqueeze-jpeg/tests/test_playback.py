"""Playback warp boxes stay inside the photo, on ARM."""
from pathlib import Path
import struct
import unittest

import pytest
from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture


class PlaybackWarpTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.shared('x70-release')

    def test_rounded_output_preserves_source_geometry(self):
        f = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'))
        symbols = modtest.mod.build.read_symbols('app')
        with (self.build / 'mods.elf').open('rb') as stream:
            symbols.update({s.name: s['st_value'] for s in
                            ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})
        seen = []
        f.h.stub(symbols['playback_prepare_image_warp'],
                 lambda ctx: seen.append(struct.unpack('<8I', ctx.read(ctx.reg('r0'), 32))) or 0,
                 label='Stock warp hardware boundary')
        parameters = f.h.alloc(48)
        # (source width, height, stride, fitted width, height) -> warp request
        cases = (((4080, 3264, 4080, 600, 480), (4080, 3264, 608, 480)),   # 5:4: 4136 > 4080
                 ((2448, 3264, 2448, 360, 480), (2448, 3264, 368, 480)),   # 3:4: 2504 > 2448
                 ((3920, 2608, 3920, 720, 479), (3920, 2608, 720, 480)),   # 35mm
                 ((4896, 2760, 4896, 720, 405), (4896, 2760, 720, 408)),   # 16:9
                 ((4896, 2760, 4896, 720, 408), (4896, 2760, 720, 408)),
                 ((4896, 1808, 4896, 720, 265), (4896, 1808, 720, 272)),   # 65:24: stock
                 ((1000, 800, 1200, 600, 480), (1000, 800, 600, 480)),    # padded row
                 ((6128, 3264, 6128, 1440, 766), (6128, 3264, 1440, 768)),
                 ((3920, 1632, 3920, 720, 299), (3920, 1632, 720, 304)),
                 ((4408, 1632, 4416, 720, 266), (4408, 1632, 720, 272)),
                 ((4000, 1664, 4000, 720, 299), (4000, 1664, 720, 304)),
                 ((4896, 3264, 4896, 720, 480), (4896, 3264, 720, 480)),
                 ((1440, 766, 1440, 720, 383), (1440, 766, 720, 384)),
                 ((320, 48, 320, 720, 108), (320, 48, 720, 108)),
                 ((320, 72, 320, 720, 162), (320, 72, 720, 162)),
                 ((320, 170, 320, 720, 384), (320, 170, 720, 384)))
        for (width, height, stride, fit_width, fit_height), expected in cases:
            with self.subTest(width=width, height=height):
                destination_stride = (fit_width + 15) & ~15
                packet = struct.pack('<8I', 0x1000000, 0x2000000, width, height,
                                     fit_width, fit_height, stride, destination_stride) + bytes(16)
                f.h.write(parameters, packet)
                seen.clear()
                self.assertEqual(f.call(symbols['shape_prepare_playback_warp'], (parameters,)), 0)
                self.assertEqual(len(seen), 1)
                self.assertEqual(seen[0][2:6], expected)
                self.assertEqual(seen[0][6:8], (stride, destination_stride))
                # The caller's playback state is unchanged.
                self.assertEqual(f.h.read(parameters, 48), packet)


if __name__ == '__main__':
    unittest.main()
