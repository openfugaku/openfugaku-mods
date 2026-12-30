"""lib/color-space's ARM row kernel (color_space_pairs.S), built by the camera toolchain and run through
DriverHarness: its bytes are the host C loop's, in both directions. Prints instructions per pair."""
from pathlib import Path
import shlex
import tempfile
import unittest

import numpy as np

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.color_space.tests import test_color_space as host  # noqa: E402
from decomp.mods.lib.tests import arm_routine as ar  # noqa: E402

TABLE_BYTES = 24596


def words():
    """Random words, equal-luma pairs, grays and the corners of the YCbCr box: every path and clamp."""
    rng = np.random.default_rng(7)
    y = rng.integers(0, 256, 4096)
    corners = [[a, b, c, d] for a in (0, 255) for b in (0, 255) for c in (0, 128, 255) for d in (0, 128, 255)]
    return np.concatenate([rng.integers(0, 256, (16384, 4)), np.c_[y, y, rng.integers(0, 256, (4096, 2))],
                           np.c_[rng.integers(0, 256, (4096, 2)), np.full((4096, 2), 128)], corners]).astype(np.uint8)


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
        flags = f'-O2 -marm -march=armv7-a -mfloat-abi=soft -I{q(LIB / "include")} -I{q(host.generate.host_include())}'
        b.in_toolchain([f'{cc} {flags} -c {q(LIB / "color_space.c")} -o {q(d / "c.o")}',
                        f'{cc} {flags} -c {q(LIB / "color_space_pairs.S")} -o {q(d / "s.o")}',
                        f'{cc} -nostdlib -Wl,-Ttext={ar.BASE:#x} -Wl,-e,0 {q(d / "c.o")} {q(d / "s.o")} -o {q(d / "k.elf")}',
                        f'{objcopy} -O binary {q(d / "k.elf")} {q(d / "k.bin")}',
                        f'{nm} {q(d / "k.elf")} > {q(d / "k.sym")}'])
        cls.code = (d / 'k.bin').read_bytes()
        cls.symbols = {s[2]: int(s[0], 16) for s in (l.split() for l in (d / 'k.sym').read_text().splitlines())
                       if len(s) == 3}
        cls.dll = host.build()

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def test_arm_rows_are_the_c_rows(self):
        cases = words()
        for direction in (host.TO_ADOBE, host.TO_SRGB):
            tables = self.h.alloc(TABLE_BYTES + 12)
            self.call('x70_color_space_prepare', (direction, tables), 2_000_000)
            plane = self.plane(cases)
            # One row: the stride (a fifth argument) is added after it and not read.
            count = self.call('x70_color_space_rows', (tables, plane, len(cases), 1), 400 * len(cases))
            expected = host.convert(self.dll, cases.reshape(1, -1, 4), direction).reshape(-1, 4)
            np.testing.assert_array_equal(self.read_plane(plane, cases), expected, direction)
            print(f'x70_color_space_rows direction {direction}: {count / len(cases):.1f} per pair')


if __name__ == '__main__':
    unittest.main()
