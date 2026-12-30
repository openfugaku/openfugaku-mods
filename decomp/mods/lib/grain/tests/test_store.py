"""X100VI LARGE through store.c on ARM: the rows match the host engine's bytes after the store's first build and
after core 1's renewal between shots, and the build, the renewal, the next shot's prepare and the rows fit their
budgets. The law the rows follow is test_store_law.py's.

store_arm.c stands in for spare memory, the caches and core 1; the store, its table and the row routine (grain_row.S
FM_grainRegionRows and x70_grain_row_seam) are the library's, built by the camera toolchain.
"""
from pathlib import Path
import random
import shlex
import struct
import tempfile
import unittest

import numpy as np
import pytest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import arm_routine as ar
from tools.film_grain.host import Engine

# Both tests build a library; the CPU slot is taken before the time limit starts.
pytestmark = pytest.mark.cpu_slots(1)

# Three regions and a partial fourth (ends in a partial quad), the first and second band rows and both seams.
WIDTH, PITCH, HEIGHT = 418, 896, 140
STRENGTH, SIZE_LARGE, SEED, SHOT_SEED = 58, 2, 0x5eed, 0xa11ce
# The store's two planes, built when LARGE is chosen (innovations, shape, both kernel passes, bins), and
# again by core 1 after each shot; the next shot's prepare then only joins it. Two independent planes measured
# 17.1 M instructions to build (one plane and its transposed copy took about 8.6 M).
BUILD_BUDGET, RENEWAL_BUDGET, JOIN_BUDGET = 18_000_000, 18_000_000, 20_000
# A new strength's table (226,428 measured), which a pair's variance changes too.
TABLE_BUDGET = 260_000
# Instructions a pixel pair over whole rows of a 4896-pixel plane, 4-pixel seams: 9.59 below the top seam (the row
# routine reading a region's rows in place two quads a step, each row's head quad cross-faded), 17.56 in the 4 seam
# rows of 128 (x70_grain_row_seam), 10.09 in all. Row by row across the regions took 9.87 in all, and more time: it
# loads far more cache lines.
ROWS_WIDTH, ROWS_PITCH, PAIR_BUDGET = 4896, 9888, 10.2
# One plane of the store: 256 rows of 128 bin pairs and the first word again (store.c STRIDE).
STORE_PLANE = 256 * 132
PAIR = 37                                       # ACROS's own grain at ISO 200, NOISE REDUCTION 0 (film-grain)


class StoreTests(unittest.TestCase):
    setUp, tearDown = ar.ArmRoutine.setUp, ar.ArmRoutine.tearDown

    @classmethod
    def setUpClass(cls):
        ar.modtest.require_toolchain()
        (ROOT / 'out').mkdir(exist_ok=True)
        cls.directory = tempfile.TemporaryDirectory(dir=ROOT / 'out')
        cls.addClassCleanup(cls.directory.cleanup)
        d = Path(cls.directory.name)
        b = ar.modtest.mod.build
        q = lambda path: shlex.quote(str(path))
        # One core here: the core-1 records compile to nothing (fm_mod_declarations.h off ARM).
        (d / 'x70mod.h').write_text('#define X70_SHARED\n#define FM_CROSS_CORE __attribute__((aligned(32)))\n#define FM_CROSS_CORE_LINE 32u\n'
                                    + ''.join(f'#define {name}(...) _Static_assert(1, "")\n' for name in
                                              ('FM_CORE1_INPUT', 'FM_CORE1_OUTPUT', 'FM_CORE1_PRIVATE',
                                               'FM_CORE1_CODE', 'FM_CORE1_DISPATCH')))
        includes = [d, LIB, LIB / 'include', *(LIB.parent / name / 'include' for name in
                                          ('spare-memory', 'memory', 'core1-caches', 'caches', 'cache-copy', 'core-jobs', 'core-jobs/handshake', 'libc'))]
        flags = '-O2 -marm -march=armv7-a -mfloat-abi=soft -ffreestanding ' + ' '.join(f'-I{q(i)}' for i in includes)
        sources = (LIB / 'exr2/grain.c', LIB / 'store.c', LIB / 'exr2/grain_row.S', LIB.parent / 'libc/string.c',
                   LIB / 'tests/store_arm.c')
        objects = [d / f'{source.stem}.o' for source in sources]
        b.in_toolchain([*(f'{q(b.CC)} {flags} -c {q(s)} -o {q(o)}' for s, o in zip(sources, objects)),
                        f'{q(b.CC)} -nostdlib -Wl,-Ttext={ar.BASE:#x} -Wl,-e,0 {" ".join(map(q, objects))} '
                        f'-o {q(d / "k.elf")}',
                        f'{q(b.OBJCOPY)} -O binary {q(d / "k.elf")} {q(d / "k.bin")}',
                        f'{q(b.LD[:-2] + "nm")} {q(d / "k.elf")} > {q(d / "k.sym")}'])
        cls.code = (d / 'k.bin').read_bytes()
        cls.symbols = {s[2]: int(s[0], 16) for s in (l.split() for l in (d / 'k.sym').read_text().splitlines())
                       if len(s) == 3}

    def call(self, name, *args, budget=200_000_000):
        result = self.h.call(self.symbols[name], args, max_instructions=budget, inject_interrupts=False)
        self.assertIsNone(result['failure'], result['failure'])
        return result

    def word(self, name):
        return int.from_bytes(self.h.read(self.symbols[name], 4), 'little')

    def plane(self, height=HEIGHT, pitch=PITCH):
        rng = random.Random(3)
        original = bytes(rng.randrange(256) for _ in range(height * pitch))
        plane = self.h.alloc(height * pitch, align=32)
        self.h.write(plane, original)
        return plane, np.frombuffer(original, np.uint8).reshape(height, pitch)

    def prepare(self, seed, width=WIDTH, pair=0):
        prepared = self.call('x70_grain_prepare', width, STRENGTH, SIZE_LARGE, 0, seed, 64, 1, pair)
        self.assertEqual(prepared['registers']['r0'], 1)
        return prepared['instructions']

    def rows(self, plane, seed, lane=0):
        self.call('x70_grain_apply_rows', plane, PITCH, WIDTH, 0, HEIGHT, SIZE_LARGE, seed, 64, 0, lane)
        return np.frombuffer(self.h.read(plane, HEIGHT * PITCH), np.uint8).reshape(HEIGHT, PITCH)

    def test_arm_rows_match_the_host_engine(self):
        plane, original = self.plane()
        built = self.prepare(SEED)
        print(f'store build: {built:,} instructions')
        self.assertLess(built, BUILD_BUDGET)
        arm = self.rows(plane, SEED)
        self.assertGreater(int((arm != original).sum()), 0)
        host = Engine()
        np.testing.assert_array_equal(arm, host.apply(original, WIDTH, STRENGTH, SIZE_LARGE, seed=SEED))
        # Core 1's lane composes the same rows.
        plane, original = self.plane()
        np.testing.assert_array_equal(self.rows(plane, SEED, lane=1),
                                      host.apply(original, WIDTH, STRENGTH, SIZE_LARGE, seed=SEED, lane=1))
        # After the shot core 1 rebuilds the store from the shot's seed.
        self.assertEqual(self.word('test_job_bytes'), 0)
        self.call('x70_grain_shot_done')
        self.assertGreater(self.word('test_job_bytes'), 0)
        renewed = self.call('x70_grain_store_core1_job', self.symbols['test_job'],
                            self.word('test_job_bytes'))['instructions']
        print(f'renewal on core 1: {renewed:,} instructions')
        self.assertLess(renewed, RENEWAL_BUDGET)
        plane, original = self.plane()
        joined = self.prepare(SHOT_SEED)
        print(f'next prepare: {joined:,} instructions')
        self.assertLess(joined, JOIN_BUDGET)
        host.shot_done()
        np.testing.assert_array_equal(self.rows(plane, SHOT_SEED),
                                      host.apply(original, WIDTH, STRENGTH, SIZE_LARGE, seed=SHOT_SEED))

    def put(self, name, value):
        self.call('test_set', self.symbols[name], value & 0xffffffff)

    def store_bytes(self):
        """Both planes of the store, as CPU0 would see them."""
        return self.h.read(self.word('grain_store_buffer'), 2 * STORE_PLANE)

    def shot(self, seed):
        """A shot read the store; afterwards core 1 is handed its renewal."""
        self.prepare(seed)
        self.call('x70_grain_shot_done')
        self.assertGreater(self.word('test_job_bytes'), 0)

    def renew_on_core1(self):
        self.call('x70_grain_store_core1_job', self.symbols['test_job'], self.word('test_job_bytes'))

    def test_a_claimed_renewal_is_waited_for_and_cpu0_writes_nothing(self):
        self.shot(SEED)
        self.renew_on_core1()            # core 1 finishes inside CPU0's wait
        self.assertGreater(self.word('test_steps'), 2 * 256, 'core 1 counts each store row as a step')
        renewed = self.store_bytes()
        self.assertLess(self.prepare(SHOT_SEED), JOIN_BUDGET)
        self.assertEqual(self.word('test_settles'), 1)
        self.assertEqual(self.store_bytes(), renewed, 'CPU0 wrote the store after a renewal')

    def want(self, pair):
        run = self.h.alloc(44, data=struct.pack('<11I', 0, 0, 0, 0, STRENGTH, SIZE_LARGE, 0, 0, 0, 1, pair))
        return self.call('x70_grain_want', run)['registers']['r0']

    def test_a_pair_beside_large_matches_the_host_engine(self):
        plane, original = self.plane()
        self.prepare(SEED, pair=PAIR)
        np.testing.assert_array_equal(self.rows(plane, SEED), Engine().apply(original, WIDTH, STRENGTH, SIZE_LARGE,
                                                                            seed=SEED, pair=PAIR))

    def test_a_development_has_core1_build_its_share(self):
        """The shot's prepare then only joins it; one whose share was never asked for builds it on CPU0."""
        self.prepare(SEED)
        self.assertEqual(self.want(PAIR), 0, 'the last shot still reads the store')
        self.call('x70_grain_shot_done')
        self.renew_on_core1()            # the renewal already takes the new share
        self.assertEqual(self.want(PAIR), 0)
        self.assertLess(self.prepare(SHOT_SEED, pair=PAIR), TABLE_BUDGET)
        self.call('x70_grain_shot_done')
        self.renew_on_core1()
        self.put('test_job_bytes', 0)
        self.assertEqual(self.want(PAIR), 0, 'the store has the share')
        self.assertEqual(self.word('test_job_bytes'), 0)
        self.assertEqual(self.want(0), 1)
        self.renew_on_core1()
        self.assertLess(self.prepare(SEED, pair=0), TABLE_BUDGET)
        self.assertGreater(self.prepare(SEED, pair=PAIR), RENEWAL_BUDGET // 2)

    def test_an_unclaimed_renewal_is_canceled_and_the_old_store_grains(self):
        self.shot(SEED)
        before = self.store_bytes()
        self.put('test_join', 0)         # core 1 never claimed it
        plane, original = self.plane()
        self.assertLess(self.prepare(SHOT_SEED), JOIN_BUDGET)
        self.assertEqual(self.store_bytes(), before)
        host = Engine()
        host.apply(original, WIDTH, STRENGTH, SIZE_LARGE, seed=SEED)
        np.testing.assert_array_equal(self.rows(plane, SHOT_SEED),
                                      host.apply(original, WIDTH, STRENGTH, SIZE_LARGE, seed=SHOT_SEED))

    def test_a_stopped_renewal_is_a_fault_until_core1_returns_then_cpu0_rebuilds(self):
        self.shot(SEED)
        before = self.store_bytes()
        self.put('test_join', -1)        # core 1 claimed it and its step count stood still
        for _ in range(2):
            prepared = self.call('x70_grain_prepare', WIDTH, STRENGTH, SIZE_LARGE, 0, SHOT_SEED, 64, 1, 0)
            self.assertEqual(prepared['registers']['r0'], 0, 'the shot is not grained')
            self.assertEqual(self.store_bytes(), before, 'CPU0 wrote a store core 1 may still write')
        self.assertEqual(self.word('x70_grain_store_faults'), 1)
        self.assertEqual(self.call('x70_grain_core1_stopped')['registers']['r0'], 1)
        self.put('test_job_bytes', 0)
        self.call('x70_grain_shot_done')
        self.assertEqual(self.word('test_job_bytes'), 0, 'no new job while core 1 may still write the store')
        # Core 1 returns from the job: the next prepare rebuilds the store on CPU0.
        self.put('test_quarantined', 0)
        self.put('test_join', 1)
        self.assertEqual(self.call('x70_grain_core1_stopped')['registers']['r0'], 0)
        plane, original = self.plane()
        self.assertGreater(self.prepare(SHOT_SEED), RENEWAL_BUDGET // 2, 'rebuilt on CPU0')
        np.testing.assert_array_equal(self.rows(plane, SHOT_SEED),
                                      Engine().apply(original, WIDTH, STRENGTH, SIZE_LARGE, seed=SHOT_SEED))

    def tile(self, plane, pitch, width, first, count, left, span, lane=0):
        """FM_GrainStore_tile over one rectangle of a plane whose row 0 is at `plane`."""
        return self.call('FM_GrainStore_tile', plane + first * pitch + 2 * left, pitch, width, first, count, left, span,
                         0, lane)['instructions']

    def test_every_division_of_the_plane_gives_the_same_bytes(self):
        """The host engine composes each region's row; the ARM engine walks whole regions. Over two band rows, three
        regions and a last one whole, of whole quads, cut inside a quad and a single group wide."""
        height, pitch = 263, 1040
        for width in (512, 416, 418, 386):
            self.prepare(SEED, width)
            source, original = self.plane(height, pitch)
            expected = Engine().apply(original, width, STRENGTH, SIZE_LARGE, seed=SEED)
            for rows, span in ((8, 256), (8, width), (2, width), (5, 128), (height, width), (7, 50), (3, 2 * 47)):
                with self.subTest(width=width, rows=rows, span=span):
                    self.h.write(source, original.tobytes())
                    for first in range(0, height, rows):
                        for left in range(0, width, span):
                            self.tile(source, pitch, width, first, min(rows, height - first), left,
                                      min(span, width - left), lane=first // rows & 1)
                    np.testing.assert_array_equal(
                        np.frombuffer(self.h.read(source, height * pitch), np.uint8).reshape(height, pitch), expected)

    def test_a_tile_writes_only_its_pixels(self):
        self.prepare(SEED)
        plane, original = self.plane()
        self.tile(plane, PITCH, WIDTH, 126, 8, 128, 256)
        after = np.frombuffer(self.h.read(plane, HEIGHT * PITCH), np.uint8).reshape(HEIGHT, PITCH)
        changed = np.argwhere(after != original)
        self.assertEqual((changed.min(axis=0) >= (126, 256)).all() and (changed.max(axis=0) < (134, 768)).all(), True)

    def test_a_tile_is_no_longer_than_two_whole_rows(self):
        """Core 1 masks interrupts for one tile (lib/plane-bands): keep it about as long as the 2 whole rows a claim
        was before tiles."""
        self.prepare(SEED, ROWS_WIDTH)
        rows, width = self.h.alloc(4), self.h.alloc(4)
        self.assertEqual(self.call('FM_GrainTile_size', rows, width)['registers']['r0'], 1)
        rows, width = (int.from_bytes(self.h.read(a, 4), 'little') for a in (rows, width))
        plane = self.h.alloc(ROWS_PITCH * 128, align=32)
        self.assertLessEqual(rows * width, 2 * ROWS_WIDTH * 1.05)
        longest = max(self.tile(plane, ROWS_PITCH, ROWS_WIDTH, first, rows, left, min(width, ROWS_WIDTH - left))
                      for first in range(0, 128, 8 * rows) for left in range(0, ROWS_WIDTH, width))
        whole = max(self.tile(plane, ROWS_PITCH, ROWS_WIDTH, first, 2, 0, ROWS_WIDTH) for first in (0, 2, 64))
        print(f'longest tile {longest:,} instructions; 2 whole rows {whole:,}')
        self.assertLessEqual(longest, whole)

    def test_instructions_a_pair(self):
        self.prepare(SEED, ROWS_WIDTH)
        plane = self.h.alloc(ROWS_PITCH * 64 + 32, align=32)
        self.h.write(plane, np.tile(np.linspace(16, 235, ROWS_PITCH, dtype=np.uint8), 64).tobytes())

        def rows(count):
            return self.call('x70_grain_apply_rows', plane, ROWS_PITCH, ROWS_WIDTH, 0, count, SIZE_LARGE, SEED, 64, 0,
                             0)['instructions']
        # Rows 0 to 127 of a band: the first 8 cross-fade with the band above, as 8 of every 128 do.
        per = (rows(64) - rows(32)) / (32 * ROWS_WIDTH / 2)
        seam = (rows(8) - rows(0)) / (8 * ROWS_WIDTH / 2)
        mean = (per * (128 - 8) + seam * 8) / 128
        print(f'LARGE rows at {ROWS_WIDTH} wide: {per:.2f} instructions a pair, {seam:.2f} in the seam rows, '
              f'{mean:.2f} on average')
        self.assertLess(mean, PAIR_BUDGET)


if __name__ == '__main__':
    unittest.main()
