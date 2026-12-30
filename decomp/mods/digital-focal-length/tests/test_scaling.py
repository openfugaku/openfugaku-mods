"""Native policy checks at the stock pre-encoder resize boundary."""
from pathlib import Path
import json
import struct
import unittest

import pytest
from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture


class ScalingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.shared('x70-release')
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                                ELFFile(stream).get_section_by_name('.symtab').iter_symbols() if s.name})

    def setUp(self):
        self.f = NativeFixture(self.build)
        self.calls = []
        self.window = (3920, 2612)
        self.shift = 0
        self.packet = self.f.h.alloc(80)
        self.source = self.f.h.alloc(28, data=struct.pack('<7I', 0, 0, 0, 9792, 9792, 3264, 0))
        self.destination = self.f.h.alloc(28)
        self.f.h.stub(self.symbols['record_current_resize_planes'], self.stock_resize,
                      label='Isolated stock packet construction; native captures cover real resampling')
        settings = self.symbols['ui_input_settings']
        self.f.put(settings + 0x67c, 1)
        self.f.put(settings + 0x688, 1)
        self.f.put(settings + 0x6c, 0)

    def preferences(self, upscale):
        text = json.dumps(dict(remember_zoom=False, upscale_jpeg=upscale)).encode()
        data = self.f.h.alloc(len(text), data=text)
        decode = self.f.get(self.symbols['focal_length_settings'] + 8)
        self.assertEqual(self.f.call(decode, (data, len(text))), 1)

    def stock_resize(self, ctx):
        destination = struct.unpack('<7I', ctx.read(ctx.arg(4), 28))
        self.calls.append(destination)
        packet = ctx.arg(6)
        if packet:
            width, height = destination[4] // 2, destination[5]
            sample_width, sample_height = self.window
            scale_x = ((sample_width >> self.shift) - 1) * 4096 // (width - 1)
            scale_y = ((sample_height >> self.shift) - 1) * 4096 // (height - 1)
            words = (1, self.shift, scale_x, scale_y, 0, 4896, 4896, 3264, 4895, 3263,
                     destination[1], destination[3] // 2, 0, 0, width, height, width - 1, height - 1, 0, 0)
            ctx.write(packet, struct.pack('<20I', *words))
        return 1

    def resize(self, width, height, *, mode=1, packet=True):
        self.calls.clear()
        initial = struct.pack('<7I', 0, 0, 0, width * 2, width * 2, height, 0)
        self.f.h.write(self.destination, initial)
        result = self.f.call(self.symbols['FM_teleconverter_resize_planes'],
                             (0, 0, mode, self.source, self.destination, self.source,
                              self.packet if packet else 0, 0))
        self.assertEqual(result, 1)
        self.assertEqual(self.f.h.read(self.destination, 28), initial)
        selected = self.calls[-1]
        self.assertEqual(selected[3], selected[4])
        return selected[4] // 2, selected[5]

    def test_native_crop_limits_and_smaller_image_sizes(self):
        self.preferences(False)
        for window, output, expected, shift in (
            ((3920, 2612), (4896, 3264), (3920, 2608), 0),
            ((2744, 1828), (4896, 3264), (2736, 1824), 0),
            ((3920, 2612), (3456, 2304), (3456, 2304), 0),
            ((2744, 1828), (3456, 2304), (2736, 1824), 0),
            ((2744, 1828), (2496, 1664), (2496, 1664), 0),
            ((3920, 2612), (4896, 3264), (3920, 2608), 1),
            ((2744, 1542), (4896, 2760), (2736, 1536), 0),
        ):
            with self.subTest(window=window, output=output, shift=shift):
                self.window, self.shift = window, shift
                self.assertEqual(self.resize(*output), expected)
                self.assertLessEqual(expected[0], window[0])
                self.assertLessEqual(expected[1], window[1])

    def test_upscale_on_keeps_stock_packet(self):
        self.preferences(True)
        self.assertEqual(self.resize(4896, 3264), (4896, 3264))
        self.assertEqual(len(self.calls), 1)

    def test_previews_raw_only_and_unzoomed_paths_keep_stock(self):
        self.preferences(False)
        self.window = (200, 120)
        self.assertEqual(self.resize(1920, 1280, mode=0), (1920, 1280))
        self.assertEqual(len(self.calls), 1)
        self.window = (3920, 2612)
        settings = self.symbols['ui_input_settings']
        self.f.put(settings + 0x6c, 1)
        self.assertEqual(self.resize(4896, 3264), (4896, 3264))
        self.f.put(settings + 0x6c, 0)
        self.f.put(settings + 0x67c, 0)
        self.assertEqual(self.resize(4896, 3264), (4896, 3264))
        self.assertEqual(self.resize(4896, 3264, packet=False), (4896, 3264))


if __name__ == '__main__':
    unittest.main()
