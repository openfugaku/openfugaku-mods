"""lib/smooth-skin built by the camera toolchain (its C and the ARM row loops, smooth_skin_row.S) and run through
DriverHarness: the bytes are the host C's, whole and split into two bands. Guards #1949's speedup on the EXR II
bodies' arm32 path (X-E2S camera 1,263 -> 952 ms a still; aarch64 bodies build their own path): instructions per luma sample stay at the R4-scheduled loops' count, and the output stage
walks a quarter row's four rows a chunk at a time."""
from pathlib import Path
import shlex
import tempfile
import unittest

import numpy as np

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.smooth_skin.tests import smooth_skin_host as host  # noqa: E402
from decomp.mods.lib.tests import arm_routine as ar  # noqa: E402
from decomp.mods.lib.smooth_skin.tests.test_smooth_skin import scene  # noqa: E402

SCRATCH_BYTES = host.ct.sizeof(host.Scratch)
BAND_BYTES = host.ct.sizeof(host.Band)


class ArmTests(unittest.TestCase):
    setUp, tearDown, call, plane = ar.ArmRoutine.setUp, ar.ArmRoutine.tearDown, ar.ArmRoutine.call, ar.ArmRoutine.plane

    @classmethod
    def setUpClass(cls):
        ar.modtest.require_toolchain()
        (ROOT / 'out').mkdir(exist_ok=True)
        cls.directory = tempfile.TemporaryDirectory(dir=ROOT / 'out')
        d = Path(cls.directory.name)
        b = ar.modtest.mod.build
        q = lambda path: shlex.quote(str(path))
        cc, objcopy, nm = q(b.CC), q(b.OBJCOPY), q(b.LD[:-2] + 'nm')
        flags = f'-O2 -marm -march=armv7-a -mfloat-abi=soft -I{q(LIB / "include")}'
        b.in_toolchain([f'{cc} {flags} -c {q(LIB / "smooth_skin.c")} -o {q(d / "c.o")}',
                        f'{cc} {flags} -c {q(LIB / "smooth_skin_row.S")} -o {q(d / "s.o")}',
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

    def memory(self):
        """Scratch for two bands, the edge rows and two band states, once per test: the harness's window is small."""
        if not hasattr(self, 'buffers'):
            self.buffers = ([self.h.alloc(SCRATCH_BYTES) for _ in range(2)], self.h.alloc(host.EDGE_ROWS * host.MAX_WIDTH * 2),
                            [(self.h.alloc(BAND_BYTES + 8) + 7) & ~7 for _ in range(2)], self.h.alloc(4896 * 32 * 2 + 16))
        return self.buffers

    def arm(self, packed, level, split=None):
        height, pairs, _ = packed.shape
        width = pairs * 2
        quads = packed.reshape(-1, 4)
        scratch, edge, bands, plane = self.memory()
        self.h.write(plane, quads.tobytes())
        if split is None:
            scratch = scratch[0]
            count = self.call('x70_smooth_skin_apply', (plane, width, height, width * 2, level, scratch),
                              600 * width * height)
        else:
            rows = min(host.EDGE_ROWS, height - split)
            self.h.write(edge, quads.tobytes()[split * width * 2:(split + rows) * width * 2])
            count = 0
            for band, first, last, e, s in ((1, split, height, 0, scratch[1]), (0, 0, split, edge, scratch[0])):
                count += self.call('x70_smooth_skin_start', (bands[band], plane, width, height, width * 2, level,
                                                             first, last, e, width * 2 if e else 0, split if e else 0,
                                                             rows if e else 0, s),
                                   2000 * width * 30)
            for _ in range(max(split, height - split)):
                for band in (1, 0):
                    count += self.call('x70_smooth_skin_rows', (bands[band],), 2400 * width)
        out = np.frombuffer(self.h.read(plane, quads.nbytes), np.uint8).reshape(packed.shape)
        return out, count

    def test_arm_bytes_are_the_host_c(self):
        for width, height, split in ((10, 9, 4), (34, 17, 5), (130, 13, 6), (258, 30, 13), (4896, 24, 12)):
            for noise in (3, 25, 90):
                packed = scene(width, height, noise=noise)
                for name, level in (('WEAK', 1), ('STRONG', 2)):
                    expected = host.apply(self.dll, packed, level)[1]
                    for part in (None, split):
                        out, _ = self.arm(packed, level, part)
                        np.testing.assert_array_equal(out, expected, f'{width} x {height} {name} noise {noise} split {part}')

    def test_instructions_a_luma_sample(self):
        counts = {rows: self.arm(scene(4896, rows), 2)[1] for rows in (16, 32)}
        per = (counts[32] - counts[16]) / (16 * 4896)
        print(f'x70_smooth_skin_apply at 4896 wide: {per:.1f} instructions a luma sample')
        self.assertLess(per, 19.3, '18.9 since #1949 (19.8 before its R4-scheduled loops)')

    def test_output_rows_a_chunk_at_a_time(self):
        """#1949: x70_smooth_skin_rows writes all four rows of a quarter row CHUNK blocks at a time, so each chunk's
        ring rows stay in the L1D (0.102 fills a luma sample against 0.164 a row at a time)."""
        width, height = 4896, 16
        _, _, _, plane = self.memory()
        rows = []
        self.h.observe(self.symbols['x70_smooth_skin_out'],
                       lambda c: rows.append(divmod(c.arg(0) - plane, width * 2) + (c.arg(4),)),
                       label='The output rows in call order')
        self.arm(scene(width, height), 1)
        chunk = 128                                   # X70_SMOOTH_SKIN_CHUNK
        self.assertEqual(len(rows), height * -(-width // 4 // chunk))
        first = rows[:5]
        self.assertEqual([r[0] for r in first[:4]], [0, 1, 2, 3], 'four rows of one quarter row before the next chunk')
        self.assertEqual(first[4][:2], (0, 8 * chunk), "row 0's second chunk: 8 bytes a block")
        self.assertTrue(all(r[2] == chunk for r in first), first)


if __name__ == '__main__':
    unittest.main()
