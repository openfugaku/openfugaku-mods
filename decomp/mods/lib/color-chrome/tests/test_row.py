"""row.c, the C row of bodies without row.S, equals law.py's integer model.

Every Color Chrome / FX Blue setting of the ordinary and REALA ACE profiles:
a full Cb x Cr sweep at several lumas and a random raster, pixel for pixel.
"""
from pathlib import Path
import subprocess
import unittest

import numpy as np

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
ROOT = Path(__file__).resolve().parents[5]
from decomp.mods.lib.color_chrome import law as model  # noqa: E402

FLAGS = ("-std=c99", "-O2", "-Wall", "-Wextra", "-Werror")
INCLUDES = ((LIB / "include").relative_to(ROOT),)


def words(table, shares, gates):
    """law.py's tables in the C layout (x70_color_chrome.h)."""
    table = table.astype(np.uint32)
    shares = shares.astype(np.uint32)
    active = table != 0
    map_words = np.where(active, shares | shares << 8 | (table & 0xff) << 16 | (table >> 8) << 24, 0)
    gate_words = gates[model.CHROME].astype(np.uint32) | gates[model.BLUE].astype(np.uint32) << 16
    return map_words.astype("<u4"), gate_words.astype("<u4")


def rasters():
    rng = np.random.default_rng(7)
    cb, cr = np.meshgrid(np.arange(256), np.arange(256))
    sweep = []
    for y0, y1 in ((0, 255), (40, 200), (128, 128), (230, 16)):
        sweep.append(np.stack([np.full(cb.shape, y0), np.full(cb.shape, y1), cb, cr], -1))
    sweep = np.concatenate(sweep).reshape(-1, 4).astype(np.uint8)
    random = rng.integers(0, 256, (64 * 512, 4), dtype=np.uint8)
    return np.concatenate([sweep, random])


class RowTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        objects = tuple(HostObject(source.relative_to(ROOT), FLAGS, INCLUDES)
                        for source in (LIB / "arch/aarch64/row.c", HERE / "row_main.c"))
        cls.executable = HostBuilder(ROOT).build_check(HostLink("color-chrome-row", objects))

    def run_row(self, map_words, gate_words, pixels):
        packed = pixels.view("<u4").reshape(-1)
        stdin = (map_words.tobytes() + gate_words.tobytes()
                 + np.uint32(len(packed)).astype("<u4").tobytes() + packed.tobytes())
        result = subprocess.run([str(self.executable)], input=stdin, capture_output=True, check=True,
                                timeout=60)
        return np.frombuffer(result.stdout, dtype="<u4").view(np.uint8).reshape(-1, 4)

    def test_every_setting_equals_the_integer_model(self):
        law = model.load()
        pixels = rasters()
        settings = [(effect, blue, False) for effect in range(3) for blue in range(3) if effect or blue]
        settings.append((0, 0, True))
        for effect, blue, reala in settings:
            with self.subTest(effect=effect, blue=blue, reala=reala):
                table, shares, gates = model.tables(model.config(law, effect, blue, reala))
                expected = model.apply(pixels[None], table, shares, gates)[0]
                actual = self.run_row(*words(table, shares, gates), pixels)
                self.assertTrue(np.array_equal(actual, expected),
                                f'{int(np.sum(np.any(actual != expected, axis=-1)))} pixels differ')
                self.assertTrue(np.array_equal(actual[:, 2:], pixels[:, 2:]))

    def test_a_word_without_darkening_is_unchanged(self):
        pixels = rasters()[:4096]
        map_words = np.zeros(128 * 128, "<u4")
        gate_words = np.full(256, 0x00ff00ff, "<u4")
        self.assertTrue(np.array_equal(self.run_row(map_words, gate_words, pixels), pixels))


if __name__ == "__main__":
    unittest.main()
