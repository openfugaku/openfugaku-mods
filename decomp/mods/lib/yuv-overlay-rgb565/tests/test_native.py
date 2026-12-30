"""Run the YUYV-to-RGB565 overlay through the Rust CPU and record its cost."""
from pathlib import Path
import unittest

import numpy as np
import pytest
from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
ROOT = Path(__file__).resolve().parents[5]
FIXTURE = LIB / 'tests/fixture'
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture

BUILD_SPECS = ('film-borders', FIXTURE.relative_to(ROOT))
BUILD_REQUEST = modtest.build_request(BUILD_SPECS, 'runtime', require_all=True)
pytestmark = pytest.mark.ninja_build(BUILD_REQUEST)

WIDTH, HEIGHT = 64, 48
BASELINE_INSTRUCTIONS = 1_761_242  # Rust CPU, 64x48 YUYV frame, original divider-based converter.


class OverlayInstructions(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.request_build(BUILD_SPECS, 'runtime', require_all=True)
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})

    def setUp(self):
        self.f = NativeFixture(self.build)

    def test_yuyv_conversion_instruction_count_does_not_rise(self):
        height, width = HEIGHT, WIDTH
        pairs = np.arange(height * width // 2, dtype=np.uint32).reshape(height, width // 2)
        video = np.empty((height, width // 2, 4), dtype=np.uint8)
        video[..., 0] = (pairs * 13 + 7) & 255
        video[..., 1] = (pairs * 29 + 41) & 255
        video[..., 2] = (pairs * 17 + 83) & 255
        video[..., 3] = (pairs * 37 + 19) & 255
        source = self.f.h.alloc(video.nbytes, data=video.tobytes())
        destination = self.f.h.alloc(height * width * 2)
        result = self.f.h.call(self.symbols['yuv_overlay_fixture'], (destination, source),
                               max_instructions=5_000_000, record_stores=False)
        self.assertIsNone(result['failure'])
        print(f'YUV overlay instructions: {result["instructions"]:,} (baseline {BASELINE_INSTRUCTIONS:,})')
        luma = np.empty((height, width), dtype=np.float64)
        luma[:, 0::2], luma[:, 1::2] = video[..., 0], video[..., 1]
        cb = np.repeat(video[..., 2].astype(np.float64) - 128, 2, axis=1)
        cr = np.repeat(video[..., 3].astype(np.float64) - 128, 2, axis=1)
        expected_rgb = np.clip(np.rint(np.stack((luma + 1.402 * cr,
                                                luma - .344136 * cb - .714136 * cr,
                                                luma + 1.772 * cb), axis=-1)), 0, 255).astype(np.uint8)
        expected = np.stack((expected_rgb[..., 0] >> 3, expected_rgb[..., 1] >> 2,
                             expected_rgb[..., 2] >> 3), axis=-1)
        pixels = np.frombuffer(self.f.h.read(destination, height * width * 2), dtype='<u2').reshape(height, width)
        actual = np.stack(((pixels >> 11) & 31, (pixels >> 5) & 63, pixels & 31), axis=-1)
        self.assertLessEqual(int(np.max(np.abs(actual.astype(np.int16) - expected.astype(np.int16)))), 1)
        self.assertLessEqual(result['instructions'], BASELINE_INSTRUCTIONS)


if __name__ == '__main__':
    unittest.main()
