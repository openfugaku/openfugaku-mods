"""SMOOTH SKIN's still pass through lib/still-passes' EXR II raster provider and its split runner (exr2/workers),
built by the camera toolchain and run through DriverHarness.

Walk 0 (rows from the split down) runs on CPU0 and walk 1 (the rows above) in the runner's core-1 job, which the
test runs itself: whole before or after CPU0's walk, or the two walks take turns call by call. Every order, one walk
alone, a core 1 that never takes the job and any saved window give the bytes of lib/smooth-skin over the window in
one band (the host C), on a plane whose rows start cache lines and on one 16 bytes into a line (RAW+JPEG's: no row
starts a line, and padding keeps each row's pixels off the next row's first line), wherever the split falls in
the range a measured share can put it. The runner's share follows from how far one walk had got when the other
finished, and the next run splits there. A core 1 that stops answering withholds the still. Kernel and cache boundaries are stubbed
(harness memory is coherent); core 1's cleans are recorded."""
from pathlib import Path
import itertools
import shlex
import struct
import tempfile
import unittest

import numpy as np

from decomp.mods.lib.smooth_skin.tests import smooth_skin_host as host
from decomp.mods.lib.smooth_skin.tests.test_smooth_skin import scene
from decomp.mods.lib.tests import arm_routine as ar

MOD = Path(__file__).resolve().parents[1]
MODS = MOD.parent
ROOT = MODS.parents[1]

WIDTH, HEIGHT, PITCH = 512, 72, 1056          # pitch: whole cache lines, as the camera's 9888
SPLIT = HEIGHT // 2
SHARES = (96, 160, 192)                       # 256ths: the ends of the kept range and a share between
EDGE_ROWS = 19                                # X70_SMOOTH_SKIN_EDGE_ROWS: the split stage's margin
OFFSETS = (0, 16)                             # into a line: JPEG's plane, and RAW+JPEG's (pitch 9888, 96 bytes padding)
LINE = 32
NONCE = 7
WINDOWS = ((0, 0, WIDTH, HEIGHT), (64, 8, 384, 56), (0, 40, WIDTH, 32), (32, 0, 448, 30))
SOURCES = ('lib/smooth-skin/smooth_skin.c', 'lib/smooth-skin/smooth_skin_row.S', 'smooth-skin/still_pass.c',
           'lib/still-passes/exr2/picture.c', 'lib/still-passes/exr2/workers/split.c', 'smooth-skin/tests/fixture.c')
INCLUDES = ('include', 'lib/libc/include', 'lib/smooth-skin/include', 'smooth-skin', 'lib/still-passes',
            'lib/still-passes/include', 'lib/still-passes/exr2/include', 'lib/look-order/include', 'lib/event/include', 'lib/caches/include', 'lib/core-jobs/include', 'lib/core-jobs/handshake/include', 'lib/core1-caches/include')


class TwoCores(unittest.TestCase):
    setUp, tearDown = ar.ArmRoutine.setUp, ar.ArmRoutine.tearDown

    @classmethod
    def setUpClass(cls):
        ar.modtest.require_toolchain()
        (ROOT / 'out').mkdir(exist_ok=True)
        cls.directory = tempfile.TemporaryDirectory(dir=ROOT / 'out')
        d = Path(cls.directory.name)
        b = ar.modtest.mod.build
        q = lambda path: shlex.quote(str(path))
        cc, objcopy, nm = q(b.CC), q(b.OBJCOPY), q(b.LD[:-2] + 'nm')
        flags = ('-O2 -marm -march=armv7-a -mfloat-abi=soft -std=gnu99 -ffreestanding -Wall '
                 + ' '.join(f'-I{q(MODS / i)}' for i in INCLUDES))
        objects = [d / f'{i}.o' for i in range(len(SOURCES))]
        b.in_toolchain([*(f'{cc} {flags} -c {q(MODS / s)} -o {q(o)}' for s, o in zip(SOURCES, objects)),
                        f'{cc} -nostdlib -Wl,-Ttext={ar.BASE:#x} -Wl,-e,fixture_run {" ".join(map(q, objects))} '
                        f'{q(ROOT / ".tools/arm-runtime/13.2.rel1/libgcc.a")} -o {q(d / "k.elf")}',
                        f'{objcopy} -O binary {q(d / "k.elf")} {q(d / "k.bin")}',
                        f'{nm} {q(d / "k.elf")} > {q(d / "k.sym")}'])
        cls.code = (d / 'k.bin').read_bytes()
        cls.symbols = {s[2]: int(s[0], 16) for s in (l.split() for l in (d / 'k.sym').read_text().splitlines())
                       if len(s) == 3}
        cls.dll = host.build()

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def boundaries(self, nonce=NONCE, wait=1, join=0, stop=False):
        s, h = self.symbols, self.h
        self.jobs, self.cleans = [], []
        def submit(context):
            payload = context.read(context.arg(2), context.arg(3))
            self.jobs.append((context.arg(1), struct.pack('<I', nonce) + payload[4:]))
            if stop:
                context.stop('core 1 runs where the test says')
            return nonce
        h.stub(s['FM_CoreJobs_submit'], submit, label="Core-1 submission: payload recorded, the test's nonce")
        h.stub(s['FM_CoreJobs_wait'], wait, label='Core 1 answered')
        h.stub(s['FM_CoreJobs_joinWithin'], join, label='A job that stopped counting rows')
        for name in ('FM_Caches_transfer', 'FM_Caches_transferEnclosing'):
            h.stub(s[name], lambda c: self.cleans.append((c.arg(0), c.arg(1))) if c.arg(2) == 0 else None or 1,
                   label='Range clean recorded; harness memory is coherent')
        h.stub(s['fixture_memory'], lambda c: h.alloc(c.arg(0) + 32) + 31 & ~31, label="The pass's scratch")

    def run_fixture(self, packed, window, level, split=1, offset=0):
        rows = np.zeros((HEIGHT, PITCH), np.uint8)
        rows[:, :WIDTH * 2] = packed.reshape(HEIGHT, -1)
        self.base = (self.h.alloc(HEIGHT * PITCH + 64) + 31 & ~31) + offset
        self.h.write(self.base, rows.tobytes())
        frame = self.h.alloc(16, data=struct.pack('<4I', *window))
        self.result = self.h.alloc(16)
        return self.call_stack((self.base, WIDTH, HEIGHT, PITCH, frame, level, split, self.result))

    def call_stack(self, args):
        """fixture_run's last four arguments go on the caller's stack."""
        sp = ar.STACK - 0x100
        self.h.write(sp, struct.pack('<4I', *args[4:]))
        result = self.h.call(self.symbols['fixture_run'], args[:4], stack_pointer=sp, align_sp=False,
                             max_instructions=400_000_000, inject_interrupts=False)
        self.assertIsNone(result['failure'], result['failure'])
        return result

    def outcome(self, result):
        return result['registers']['r0'], struct.unpack('<2I', self.h.read(self.result, 8))

    def split_and_share(self):
        return struct.unpack('<2I', self.h.read(self.result + 8, 8))

    def plane(self):
        rows = np.frombuffer(self.h.read(self.base, HEIGHT * PITCH), np.uint8).reshape(HEIGHT, PITCH)
        return rows[:, :WIDTH * 2].reshape(HEIGHT, WIDTH // 2, 4)

    def reference(self, packed, window, level):
        x, y, width, height = window
        expected = packed.copy()
        part = np.ascontiguousarray(packed[y:y + height, x // 2:(x + width) // 2])
        expected[y:y + height, x // 2:(x + width) // 2] = host.apply(self.dll, part, level)[1]
        return expected

    def core1(self):
        function, payload = self.jobs[0]
        address = self.h.alloc(len(payload), data=payload)
        result = self.h.call(function, (address, len(payload)), max_instructions=400_000_000, inject_interrupts=False)
        self.assertIsNone(result['failure'], result['failure'])

    def walk(self, index, calls=None, expected_split=SPLIT):
        """Calls of one walk through the job's step: 1 once finished."""
        job = struct.unpack('<2I', self.jobs[0][1][:8])[1]
        step, context, split = struct.unpack('<3I', self.h.read(job, 12))
        self.assertEqual(split, expected_split)
        done, answer = self.h.alloc(4), 0
        while not answer and calls != 0:
            result = self.h.call(step, (context, index, done), max_instructions=50_000_000, inject_interrupts=False)
            self.assertIsNone(result['failure'], result['failure'])
            answer = result['registers']['r0']
            self.assertNotEqual(answer, 0xffffffff, 'a walk refused its progress')
            calls = None if calls is None else calls - 1
        return answer

    def test_every_order_gives_the_bytes_of_one_band(self):
        for window in WINDOWS:
            for level in (1, 2):
                packed = scene(WIDTH, HEIGHT, seed=level, noise=25)
                expected = self.reference(packed, window, level)
                for offset, order in itertools.product(OFFSETS, ('core 1 first', 'CPU0 first', 'turns')):
                    with self.subTest(window=window, level=level, offset=offset, order=order):
                        self.tearDown()
                        self.setUp()
                        self.boundaries(stop=True)
                        self.run_fixture(packed, window, level, offset=offset)
                        if order == 'core 1 first':
                            self.core1()
                            self.walk(0)
                        elif order == 'CPU0 first':
                            self.walk(0)
                            self.core1()
                        else:
                            top = bottom = 0
                            while not (top and bottom):
                                top = top or self.walk(1, calls=1)
                                bottom = bottom or self.walk(0, calls=1)
                        np.testing.assert_array_equal(self.plane(), expected)

    def test_every_share_gives_the_bytes_of_one_band(self):
        """Rows start a line or sit 16 bytes into one with 32 bytes of padding, so the split is the row at the
        share itself, or the last row with SMOOTH SKIN's 19 edge rows below it."""
        for share in SHARES:
            split = min(HEIGHT * share >> 8, HEIGHT - EDGE_ROWS)
            for window in WINDOWS[:2]:
                packed = scene(WIDTH, HEIGHT, seed=share, noise=25)
                expected = self.reference(packed, window, 2)
                for offset, order in itertools.product(OFFSETS, ('core 1 first', 'CPU0 first', 'turns')):
                    with self.subTest(share=share, window=window, offset=offset, order=order):
                        self.tearDown()
                        self.setUp()
                        self.boundaries(stop=True)
                        self.h.call(self.symbols['fixture_share'], (share,), inject_interrupts=False)
                        self.run_fixture(packed, window, 2, offset=offset)
                        if order == 'core 1 first':
                            self.core1()
                            self.walk(0, expected_split=split)
                        elif order == 'CPU0 first':
                            self.walk(0, expected_split=split)
                            self.core1()
                        else:
                            top = bottom = 0
                            while not (top and bottom):
                                top = top or self.walk(1, calls=1, expected_split=split)
                                bottom = bottom or self.walk(0, calls=1, expected_split=split)
                        np.testing.assert_array_equal(self.plane(), expected)

    def test_the_measured_share_moves_the_next_split(self):
        """Core 1's progress and its note of CPU0's rows are written, as core 1 writes shared memory, where it
        would write them: at submission (core 1 then runs during CPU0's walk) and when CPU0 waits for it."""
        s, h = self.symbols, self.h
        rows0 = HEIGHT - SPLIT
        for case, core1_rows, cpu0_seen, share in (('CPU0 finished first', 24, None, 256 * 24 // (24 + rows0)),
                                                   ('core 1 finished first', SPLIT, 18, 256 * SPLIT // (SPLIT + 18)),
                                                   ('core 1 nearly idle', 2, None, 96)):
            with self.subTest(case=case):
                self.tearDown()
                self.setUp()
                h = self.h
                h.stub(s['FM_CoreJobs_joinWithin'], 0, label='A job that stopped counting rows')
                for name in ('FM_Caches_transfer', 'FM_Caches_transferEnclosing'):
                    h.stub(s[name], 1, label='Harness memory is coherent')
                h.stub(s['fixture_memory'], lambda c: h.alloc(c.arg(0) + 32) + 31 & ~31, label="The pass's scratch")
                def submit(context, core1_rows=core1_rows, cpu0_seen=cpu0_seen):
                    context.write(s['split_rows'], struct.pack('<I', core1_rows))
                    if cpu0_seen is not None:
                        context.write(s['cpu0_rows_seen'], struct.pack('<I', cpu0_seen))
                    return NONCE
                def wait(context):
                    context.write(s['split_answer'], struct.pack('<i', 1))
                    return 1
                h.stub(s['FM_CoreJobs_submit'], submit, label='Core 1 took the job and wrote rows during walk 0')
                h.stub(s['FM_CoreJobs_wait'], wait, label='Core 1 finished walk 1')
                packed = scene(WIDTH, HEIGHT, noise=25)
                applied, (status, _) = self.outcome(self.run_fixture(packed, WINDOWS[0], 2))
                split, measured = self.split_and_share()
                self.assertEqual((applied, status, split), (1, 0, SPLIT))
                self.assertEqual(measured, max(share, 1) if case != 'core 1 nearly idle' else 256 * 2 // (2 + rows0))
                kept = min(max(measured, 96), 192)
                self.outcome(self.run_fixture(packed, WINDOWS[0], 2))
                self.assertEqual(self.split_and_share()[0], min(HEIGHT * kept >> 8, HEIGHT - EDGE_ROWS),
                                 'the next run splits at the kept share')

    def test_core1_cleans_only_its_rows(self):
        packed = scene(WIDTH, HEIGHT, noise=25)
        for offset in OFFSETS:
            with self.subTest(offset=offset):
                self.tearDown()
                self.setUp()
                self.boundaries(stop=True)
                self.run_fixture(packed, WINDOWS[0], 2, offset=offset)
                self.cleans.clear()
                self.core1()
                rows = [c for c in self.cleans if self.base <= c[0] < self.base + HEIGHT * PITCH]
                self.assertTrue(rows)
                self.assertTrue(all(a + n <= self.base + (SPLIT - 1) * PITCH + WIDTH * 2 for a, n in rows),
                                'core 1 cleans only rows above the split')
                # Whole lines: none that core 1 cleans holds a byte of CPU0's first row.
                first = (self.base + SPLIT * PITCH) // LINE
                self.assertTrue(all((a + n - 1) // LINE < first for a, n in rows),
                                "core 1's lines stop before the split row's first line")

    def test_one_walk_and_a_refused_core1_give_the_same_bytes(self):
        packed = scene(WIDTH, HEIGHT, noise=25)
        for window in WINDOWS:
            for split, nonce, expected_status in ((0, 0, 9), (1, 0, 1)):
                with self.subTest(window=window, split=split):
                    self.tearDown()
                    self.setUp()
                    self.boundaries(nonce=nonce)
                    applied, (status, _) = self.outcome(self.run_fixture(packed, window, 2, split))
                    self.assertEqual((applied, status), (1, expected_status))
                    np.testing.assert_array_equal(self.plane(), self.reference(packed, window, 2))

    def test_an_abandoned_core1_withholds_the_still(self):
        self.boundaries(wait=0, join=0xffffffff)
        applied, (status, _) = self.outcome(self.run_fixture(scene(WIDTH, HEIGHT, noise=25), WINDOWS[0], 2))
        self.assertEqual((applied, status), (2, 3), 'withheld: FM_StillRejectEncode drops the JPEG')


if __name__ == '__main__':
    unittest.main()
