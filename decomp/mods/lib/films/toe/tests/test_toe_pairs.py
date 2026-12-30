"""lib/films/toe's ARM pair kernels (toe_pairs.S), built by the camera toolchain and run through DriverHarness: their
bytes are the host C loops' (toe.c) for color, gray and mixed words, wide and narrow lookups, every count from 0 to
9 words and a full row. Prints instructions per pair."""
import ctypes
from pathlib import Path
import shlex
import tempfile
import unittest

import numpy as np

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
ROOT = LIB.parents[4]
from decomp.mods.lib.tests import arm_routine as ar  # noqa: E402
from decomp.mods.lib.films.toe.tests import test_toe as host  # noqa: E402
from decomp.mods.lib.films.toe.tests import toe_reference as ref  # noqa: E402

RNG = np.random.default_rng(11)
ROW = 2448                                  # pairs in a 4896-wide still row


def lookup(band):
    """A film_toe_table's bytes, its luma and chroma: every luma changed, or only those in band."""
    luma = np.sort(RNG.integers(0, 256, 256)).astype(np.uint8)
    chroma = RNG.integers(128, 513, 256).astype(np.uint16)
    if band:
        outside = (np.arange(256) < band[0]) | (np.arange(256) > band[1])
        luma[outside], chroma[outside] = np.arange(256)[outside], 256
    first, last = ref.span(luma, chroma)
    return luma.tobytes() + chroma.astype('<u2').tobytes() + bytes([first, last, 0, 0]), luma, chroma


def planes():
    """Color words (with the chroma extremes), gray words, and gray with scattered color."""
    color = RNG.integers(0, 256, (ROW, 4), dtype=np.uint8)
    color[:8, 2:] = [[0, 255], [255, 0], [0, 0], [255, 255], [127, 129], [129, 127], [128, 0], [0, 128]]
    gray = color.copy()
    gray[:, 2:] = 128
    mixed = gray.copy()
    mixed[RNG.integers(0, ROW, 40)] = color[:40]
    return {'color': color, 'gray': gray, 'mixed': mixed}


class PairsTests(unittest.TestCase):
    setUp, tearDown, call, plane, read_plane = (ar.ArmRoutine.setUp, ar.ArmRoutine.tearDown, ar.ArmRoutine.call,
                                                ar.ArmRoutine.plane, ar.ArmRoutine.read_plane)

    @classmethod
    def setUpClass(cls):
        ar.modtest.require_toolchain()
        cls.directory = tempfile.TemporaryDirectory()
        d = Path(cls.directory.name)
        b = ar.modtest.mod.build
        q = lambda path: shlex.quote(str(path))
        cc, objcopy, nm = q(b.CC), q(b.OBJCOPY), q(b.LD[:-2] + 'nm')
        b.in_toolchain([f'{cc} -marm -march=armv7-a -c {q(LIB / "toe_pairs.S")} -o {q(d / "s.o")}',
                        f'{cc} -nostdlib -Wl,-Ttext={ar.BASE:#x} -Wl,-e,0 {q(d / "s.o")} -o {q(d / "k.elf")}',
                        f'{objcopy} -O binary {q(d / "k.elf")} {q(d / "k.bin")}',
                        f'{nm} {q(d / "k.elf")} > {q(d / "k.sym")}'])
        cls.code = (d / 'k.bin').read_bytes()
        cls.symbols = {s[2]: int(s[0], 16) for s in (l.split() for l in (d / 'k.sym').read_text().splitlines())
                       if len(s) == 3}
        cls.c = host.native()

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def host(self, name, words, table):
        buffer = words.copy().view('<u4').ravel()
        pointer = buffer.ctypes.data_as(ctypes.POINTER(ctypes.c_uint32))
        end = ctypes.cast(ctypes.addressof(pointer.contents) + buffer.nbytes, ctypes.POINTER(ctypes.c_uint32))
        getattr(self.c, name)(pointer, end, ctypes.byref(table))
        return buffer.view(np.uint8).reshape(-1, 4)

    def test_arm_pairs_are_the_c_pairs(self):
        for band in (None, (1, 40)):
            data, luma, chroma = lookup(band)
            table = host.Table()
            table.luma[:], table.chroma[:] = luma.tolist(), chroma.tolist()
            table.first, table.last = data[768], data[769]
            address = self.h.alloc(len(data))
            self.h.write(address, data)
            for kind, words in planes().items():
                for name in ('film_toe_pairs', 'film_toe_gray_pairs'):
                    plane = self.plane(words[:1])
                    self.call(name, (plane, plane, address), 100)           # no words: returns
                    for count in (*range(1, 10), ROW):
                        cut = words[:count]
                        plane = self.plane(cut)
                        n = self.call(name, (plane, plane + cut.nbytes, address), 200 + 40 * count)
                        np.testing.assert_array_equal(self.read_plane(plane, cut), self.host(name, cut, table),
                                                      (band, kind, name, count))
                    print(f'{name} {kind} band {band}: {n / ROW:.2f} per pair')
                    # The scheduled kernels' counts (still-performance.md): a refactor that slows them fails here.
                    bound = {('film_toe_gray_pairs', 'gray'): 7.6, ('film_toe_gray_pairs', 'mixed'): 8.7,
                             ('film_toe_pairs', 'color'): 20.6}.get((name, kind))
                    if bound:
                        self.assertLess(n / ROW, bound, ('EXR II arm32 kernel (X70, X-E2, X-E2S): ', name, kind, band))


if __name__ == '__main__':
    unittest.main()
