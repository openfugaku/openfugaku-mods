"""lib/clarity built by the camera toolchain and run through DriverHarness: the base and the bytes are the host C's,
whole, in 8-row bands and split between two cores' row ranges, for every cell size. Prints
instructions a luma sample of the rows."""
import ctypes as ct
from pathlib import Path
import shlex
import tempfile
import unittest

import numpy as np

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.clarity.tests import clarity_host as host  # noqa: E402
from decomp.mods.lib.clarity.tests import clarity_scenes as scenes  # noqa: E402
from decomp.mods.lib.tests import arm_routine as ar  # noqa: E402

SHOT_BYTES = ct.sizeof(host.Shot)
SCRATCH_BYTES = ct.sizeof(host.Scratch)
BASE_OFFSET = host.Shot.base.offset
# Widths with partial cells and partial strips at every cell size (4, 8, 16 and 32 pixels).
SIZES = ((34, 17), (130, 97), (612, 40), (1226, 100), (2450, 70), (4896, 40))


class ArmTests(unittest.TestCase):
    setUp, tearDown, call = ar.ArmRoutine.setUp, ar.ArmRoutine.tearDown, ar.ArmRoutine.call

    @classmethod
    def setUpClass(cls):
        ar.modtest.require_toolchain()
        (ROOT / 'out').mkdir(exist_ok=True)
        cls.directory = tempfile.TemporaryDirectory(dir=ROOT / 'out')
        d = Path(cls.directory.name)
        b = ar.modtest.mod.build
        q = lambda path: shlex.quote(str(path))
        cc, objcopy, nm = q(b.CC), q(b.OBJCOPY), q(b.LD[:-2] + 'nm')
        flags = f'-O2 -fno-strict-aliasing -marm -march=armv7-a -mfloat-abi=soft -I{q(LIB / "include")}'
        runtime = q(ROOT / '.tools/arm-runtime/13.2.rel1/libgcc.a')
        objects = [d / f'{name}.o' for name in ('clarity', 'segment_32', 'means_32')]
        sources = (LIB / 'clarity.c', LIB / 'arch/arm32/segment_32.S', LIB / 'arch/arm32/means_32.S')
        b.in_toolchain([f'{cc} {flags} -c {q(src)} -o {q(obj)}' for src, obj in zip(sources, objects)] +
                       [f'{cc} -nostdlib -Wl,-Ttext={ar.BASE:#x} -Wl,-e,0 {" ".join(q(o) for o in objects)} {runtime} '
                        f'-o {q(d / "k.elf")}',
                        f'{objcopy} -O binary {q(d / "k.elf")} {q(d / "k.bin")}',
                        f'{nm} {q(d / "k.elf")} > {q(d / "k.sym")}'])
        cls.code = (d / 'k.bin').read_bytes()
        cls.symbols = {s[2]: int(s[0], 16) for s in (l.split() for l in (d / 'k.sym').read_text().splitlines())
                       if len(s) == 3}
        cls.engine = host.Engine(host.build())

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def arm(self, packed, value, splits):
        """Analyze and prepare on ARM, then for each list of (first, count) rewrite the plane and run those rows
        (the rows change only the plane). Returns (outs, base, the rows' instructions for each list)."""
        height, pairs, _ = packed.shape
        if not hasattr(self, 'buffers'):
            self.buffers = (self.h.alloc(SHOT_BYTES + 32), self.h.alloc(SCRATCH_BYTES + 32),
                            self.h.alloc(4896 * 2 * 100 + 64))
        shot, scratch, plane = self.buffers
        stride = pairs * 4
        self.h.write(plane, packed.tobytes())
        self.call('x70_clarity_analyze', (plane, pairs * 2, height, stride, shot, scratch),
                  400 * pairs * height + 40_000_000)
        self.call('x70_clarity_prepare', (value & 0xffffffff, shot), 2_000_000)
        cells = int.from_bytes(self.h.read(shot + 12, 4), 'little') * int.from_bytes(self.h.read(shot + 16, 4), 'little')
        base = np.frombuffer(self.h.read(shot + BASE_OFFSET, 2 * cells), '<u2')
        outs, counts = [], []
        for ranges in splits:
            self.h.write(plane, packed.tobytes())
            counts.append(sum(self.call('x70_clarity_rows', (shot, plane + first * stride, rows, stride, first),
                                        40 * pairs * rows + 10_000) for first, rows in ranges))
            outs.append(np.frombuffer(self.h.read(plane, packed.nbytes), np.uint8).reshape(packed.shape))
        return outs, base, counts

    def test_arm_bytes_are_the_host_c(self):
        for width, height in SIZES:
            packed = scenes.blobs(width, height)
            bands = [(r, min(8, height - r)) for r in range(0, height, 8)]
            split = height // 2 + 1
            splits = {'whole': [(0, height)], 'bands': bands, 'two cores': [(split, height - split), (0, split)]}
            for value in (-5, -2, 1, 5):   # 1 and -2 take the quiet skip
                expected, h = self.engine.run(packed, value)
                outs, base, _ = self.arm(packed, value, splits.values())
                np.testing.assert_array_equal(base, h.reshape(-1), f'{width} x {height} base')
                for name, out in zip(splits, outs):
                    np.testing.assert_array_equal(out, expected, f'{width} x {height} {value:+d} {name}')

    def test_instructions_a_luma_sample(self):
        packed = scenes.blobs(4896, 96)
        _, _, (count,) = self.arm(packed, 5, [[(r, 8) for r in range(0, 96, 8)]])
        per = count / (4896 * 96)
        print(f'x70_clarity_rows at 4896 wide in 8-row bands: {per:.2f} instructions a luma sample')
        self.assertLess(per, 5.4, 'EXR II arm32 kernel (X70, X-E2, X-E2S): 5.30 with #684\'s R4-scheduled row loops')

    def test_instructions_smaller_cells(self):
        # Smaller planes (an M or S still, an editor preview) run the 16- and 8-pixel cell kernels; 1500 wide
        # took 9.53 in the C segments before them, 6.17 with them.
        for width, bound in ((3008, 5.6), (1500, 6.5)):
            packed = scenes.blobs(width, 96)
            _, _, (count,) = self.arm(packed, 5, [[(r, 8) for r in range(0, 96, 8)]])
            per = count / (width * 96)
            print(f'x70_clarity_rows at {width} wide in 8-row bands: {per:.2f} instructions a luma sample')
            self.assertLess(per, bound, f'{width} wide')


if __name__ == '__main__':
    unittest.main()
