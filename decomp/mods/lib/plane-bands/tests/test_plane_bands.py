"""lib/plane-bands on the Rust CPU: the in-place choice for planes whose
lines hold one row's data each (RAW+JPEG's, 16 bytes into a line), and core
1's in-place job over such a plane.

lib/core1-job's calls are stubbed at their own addresses and the job's
payload recorded; cache maintenance is recorded (harness memory is
coherent). Core 1 is the harness: a test runs the job function directly."""
from pathlib import Path
import random
import struct
import unittest

from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture

PITCH, ROW_BYTES, HEIGHT, BAND_ROWS = 9888, 4896 * 2, 12, 2
BANDS = HEIGHT // 2 // BAND_ROWS
NONCE = 7
JOB = '<8I'                     # nonce, bands, plane, stride, row_bytes, count, in_place, meet


class PlaneBandsFixture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB/'tests/fixture')
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})

    def setUp(self):
        self.f = NativeFixture(self.build)
        s, h = self.symbols, self.f.h
        self.s = s
        self.jobs, self.cleans, self.invalidates = [], [], []
        self.nonce = 0
        def submit(context):
            self.jobs.append(struct.unpack(JOB, context.read(context.arg(2), 32)) + (context.arg(3),))
            return self.nonce
        h.stub(s['FM_CoreJobs_submit'], submit, label='Core-1 submission: payload recorded, nonce chosen by the test')
        for name, value in (('FM_CoreJobs_quarantined', 0), ('FM_CoreJobs_claim', 1), ('FM_CoreJobs_stillLive', 1),
                            ('FM_CoreJobs_finish', 0), ('FM_CoreJobs_wait', 0), ('FM_CoreJobs_cancelQuarantine', 0)):
            h.stub(s[name], value, label='lib/core1-job boundary')
        def maintain(c):
            kind = {0: 'clean', 1: 'invalidate', 2: 'clean_invalidate'}[c.arg(2)]
            if kind == 'clean':
                self.cleans.append((c.arg(0), c.arg(1)))
            elif kind == 'invalidate':
                self.invalidates.append((c.arg(0), c.arg(1)))
            return 1
        for name in ('FM_Caches_transfer', 'FM_Caches_transferEnclosing'):
            h.stub(s[name], maintain, label='Cache maintenance recorded; harness memory is coherent')
        if 'FM_Core1Caches_drop' in s:
            h.stub(s['FM_Core1Caches_drop'], 0, label='Core-1 cache drop; harness memory is coherent')

    def plane(self, offset, pitch=PITCH, height=HEIGHT):
        base = self.f.h.alloc(height * pitch + 64, align=32)
        original = random.Random(3).randbytes(height * pitch + 64)
        self.f.h.write(base, original)
        return base + offset, original[offset:offset + height * pitch]

    def read(self, plane, pitch=PITCH, height=HEIGHT):
        return self.f.h.read(plane, height * pitch)

    def run_pass(self, plane, pitch=PITCH, row_bytes=ROW_BYTES, height=HEIGHT):
        result = self.f.h.alloc(12)
        status = self.f.call(self.s['fixture_run'], (plane, pitch, row_bytes, height, result),
                             max_instructions=50_000_000)
        self.assertEqual(status, 0)
        return struct.unpack('<3I', self.f.h.read(result, 12))   # core1_bands, status, in_place

    def reference(self, original, pitch=PITCH, row_bytes=ROW_BYTES, height=HEIGHT):
        rows = bytearray(original)
        for r in range(height):
            for i in range(row_bytes):
                rows[r * pitch + i] = (rows[r * pitch + i] * 3 + r + i) & 0xff
        return bytes(rows)

    def test_raw_jpeg_plane_runs_in_place(self):
        plane, original = self.plane(16)
        expected = self.reference(original)
        self.nonce = NONCE
        core1_bands, status, in_place = self.run_pass(plane)
        self.assertEqual((status, in_place, core1_bands), (0, 1, 0))
        self.assertEqual(self.jobs[0][6], 1, 'the job runs in place')
        self.assertEqual(self.f.get(self.s['x70_plane_bands_record'] + 12), BANDS, 'CPU0 took every band')
        self.assertEqual(self.read(plane), expected, 'the same bytes as CPU0 alone')

    def test_core1_job_in_place_cleans_only_its_rows(self):
        plane, original = self.plane(16)
        expected = self.reference(original)
        job = self.f.h.alloc(32, data=struct.pack(JOB, NONCE, self.s['fixture_bands'], plane, PITCH, ROW_BYTES,
                                                  BANDS, 1, 0))
        counters = self.s['fixture_counters']
        self.f.call(self.s['fixture_job'], (job, ROW_BYTES, BANDS), max_instructions=50_000_000)
        # published, copied, claimed, limit
        self.assertEqual(struct.unpack('<4I', self.f.h.read(counters, 16)), (BANDS, 0, BANDS, BANDS))
        split = BANDS * BAND_ROWS * PITCH
        self.assertEqual(self.read(plane)[:split], expected[:split])
        self.assertEqual(self.read(plane)[split:], original[split:], "CPU0's rows untouched")
        self.assertEqual(len(self.cleans), BANDS)
        self.assertEqual(self.invalidates, self.cleans, "core 1 invalidates each band's rows before reading them")
        for band, (start, length) in enumerate(self.cleans):
            first = plane + band * BAND_ROWS * PITCH
            self.assertEqual((start, length), (first, (BAND_ROWS - 1) * PITCH + ROW_BYTES))
            self.assertEqual(first % 32, 16, 'the band starts 16 bytes into a line')
            self.assertLess((start + length - 1) // 32, (first + BAND_ROWS * PITCH) // 32,
                            "the band's last line is not the next band's first")

    def test_line_holding_two_rows_copies(self):
        # Pitch 9800 on a line: row 0 ends before row 1's line, but row 1
        # (8 bytes into a line) ends in row 2's first line.
        for offset, pitch, row_bytes, scheme in ((0, 9800, ROW_BYTES, 0), (16, PITCH, PITCH - 16, 1),
                                                 (16, PITCH, PITCH - 12, 0), (0, PITCH, PITCH, 1)):
            with self.subTest(offset=offset, pitch=pitch, row_bytes=row_bytes):
                self.jobs.clear()
                plane, original = self.plane(offset, pitch)
                self.assertEqual(self.run_pass(plane, pitch, row_bytes), (0, 1, 0), 'CPU0 alone (no nonce)')
                self.assertEqual(self.jobs[0][6], scheme)
                self.assertEqual(self.read(plane, pitch), self.reference(original, pitch, row_bytes))


if __name__ == '__main__':
    unittest.main()
