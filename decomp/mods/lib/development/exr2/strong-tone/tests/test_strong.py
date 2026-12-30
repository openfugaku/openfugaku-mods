"""STRONG's generated tables against the X100VI 1.31 records, and strong_tone.c's pass selection on the host."""
import functools
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

import numpy as np

from tools import stock_facts

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[5]
spec = importlib.util.spec_from_file_location('d_range_priority_generate', MOD / 'generate.py')
generate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generate)

STRONG, WEAK, OFF = 3, 2, 0
DR400, DR200 = 2, 1
SOFT, ZERO = 4, 2            # stock option index of -2 and 0
PROVIA, ASTIA, VELVIA, ETERNA, REALA = 0, 1, 3, 14, 18
B = np.arange(64, 4096)


@functools.lru_cache
def provia_curve(firmware_id='xe2s-111'):
    """PROVIA's stock film curve at DR400 (segment exponents, 28 points)."""
    import sys
    from tools.film_sim_recipes import curve, recipe
    films = generate.films()
    firmware, cfg = films.stock_film_sources(firmware_id)
    c = curve(firmware, recipe(firmware, cfg, 0, 0)['tone_curve_selectors'][0]['curve_a_by_dr_slot'][3])
    return tuple(c['segment_log2']), tuple(c['points'])


class Strong(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = {fid: generate.strong_tables(fid)[0] for fid in ('xe2s-111', 'x70-110')}
        cls.strong = cls.data['xe2s-111']
        out = MOD / 'out/tests/host'
        out.mkdir(parents=True, exist_ok=True)
        cls.directory = tempfile.TemporaryDirectory(dir=out)
        gen = Path(cls.directory.name)
        generate.generate(gen, 'xe2s-111')
        cls.exe = gen / 'strong'
        subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                        '-I', str(MOD / 'tests/host'), '-I', str(gen),
                        '-I', str(ROOT / 'decomp/mods/lib/film-engine/include'), '-I', str(ROOT / 'decomp/mods/lib/event/include'),
                        *stock_facts.include_flags(),
                        str(MOD / 'tests/strong_driver.c'), '-o', str(cls.exe)],
                       check=True, timeout=60)

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def run_pass(self, mode, dr, h, s, film, gain, curve=None):
        segments, points = curve or provia_curve()
        lines = subprocess.run([str(self.exe), *map(str, (mode, dr, h, s, film, *gain, *segments, *points))],
                               capture_output=True, text=True, check=True).stdout.splitlines()
        self.points = list(map(int, lines[2].split()))
        self.strong_pass = int(lines[3])
        return list(map(int, lines[0].split())), list(map(int, lines[1].split()))

    def test_x70_has_the_same_records_and_tables(self):
        x70, xe2s = self.data['x70-110'], self.strong
        self.assertEqual(x70['reference'], xe2s['reference'])
        self.assertEqual(x70['tables'], xe2s['tables'])

    def test_tables_follow_the_x100vi_strong_records_from_b_64(self):
        for look, table in zip(generate.LOOKS, self.strong['tables']):
            target = generate.bezier(self.strong['x100vi'][look], generate.X100VI_WIDTHS, B)
            body = generate.bezier(table, generate.BODY_WIDTHS, B)
            self.assertLess(np.abs(body / target - 1).max(), 0.005, look)
            self.assertLessEqual(max(table), generate.CAP)

    def test_film_looks(self):
        looks = self.strong['looks']
        self.assertEqual(generate.LOOKS[looks[ETERNA]], 3)
        self.assertEqual(generate.LOOKS[looks[REALA]], 22)
        self.assertEqual({generate.LOOKS[looks[v]] for v in range(14)}, {1})

    def test_strong_dr400_soft_pass_takes_the_film_table(self):
        reference = self.strong['reference']
        for film, look in ((PROVIA, 0), (VELVIA, 0), (ETERNA, 1), (REALA, 4), (230, 0)):
            gain, _ = self.run_pass(STRONG, DR400, SOFT, SOFT, film, reference)
            self.assertEqual(gain, self.strong['tables'][look], film)

    def test_other_records_take_the_relative_change(self):
        record = [588, 600, 560, 520, 470, 440, 416, 390, 370, 360, 346, 340, 330, 320, 310, 304, 300, 305, 310, 400,
                  480, 512]
        gain, _ = self.run_pass(STRONG, DR400, SOFT, SOFT, PROVIA, record)
        expected = [min(generate.CAP, (v * r + 2048) >> 12) for v, r in zip(record, self.strong['ratios'][0])]
        self.assertEqual(gain, expected)

    def test_strong_reports_only_the_dr400_soft_strong_pass(self):
        """lib/films' X100VI-row films apply their row's own STRONG ratio when d_range_priority_strong says the
        pass is STRONG (lib/film-engine test_x100vi_hs checks the result against the X100VI STRONG records)."""
        row = list(self.strong['reference'])
        for mode, dr, h, s, want in ((STRONG, DR400, SOFT, SOFT, 1), (WEAK, DR400, SOFT, SOFT, 0),
                                     (STRONG, DR200, SOFT, SOFT, 0), (STRONG, DR400, ZERO, SOFT, 0),
                                     (OFF, DR400, SOFT, SOFT, 0)):
            self.run_pass(mode, dr, h, s, ETERNA, row)
            self.assertEqual(self.strong_pass, want, (mode, dr, h, s))

    def test_other_passes_keep_their_table_and_bands(self):
        reference = self.strong['reference']
        stock_bands = [0xa5] * 4 + [-23131, 0xa5a5] * 5
        for case in ((WEAK, DR400, SOFT, SOFT), (OFF, DR400, SOFT, SOFT), (STRONG, DR200, SOFT, SOFT),
                     (STRONG, DR400, ZERO, SOFT), (STRONG, DR400, SOFT, ZERO)):
            gain, bands = self.run_pass(*case, VELVIA, reference)
            self.assertEqual(gain, reference, case)
            self.assertEqual(bands, stock_bands, case)

    def test_strong_curve_toe_follows_the_x100vi_gain(self):
        segments, points = provia_curve()
        widths = [16 << s for s in segments]
        x = np.arange(4096)
        stock = generate.bezier(points, widths, x).astype(float)
        b = np.arange(4096)
        body = generate.bezier(self.strong['tables'][0], generate.BODY_WIDTHS, b) * b / 512.0
        x100vi = generate.bezier(self.strong['x100vi'][1], generate.X100VI_WIDTHS, b) * b / 512.0
        target = np.interp(np.interp(np.interp(x, np.maximum.accumulate(body), b), b, x100vi), x, stock)
        self.run_pass(STRONG, DR400, SOFT, SOFT, PROVIA, self.strong['reference'], (segments, points))
        got = generate.bezier(self.points, widths, x)
        self.assertLess(np.abs(got - target)[:1024].max() / 64, 1.5)      # 8-bit levels
        self.assertEqual(self.points[15:], list(points[15:]))                      # segments from x = 1024 keep stock
        self.assertGreater(got[64] - stock[64], 4 * 64)                      # the toe is lifted

    def test_other_passes_keep_their_curve(self):
        for case in ((WEAK, DR400, SOFT, SOFT), (STRONG, DR200, SOFT, SOFT), (STRONG, DR400, ZERO, SOFT)):
            self.run_pass(*case, PROVIA, self.strong['reference'])
            self.assertEqual(self.points, list(provia_curve()[1]), case)

    def test_velvia_and_astia_strong_bands(self):
        for film in (VELVIA, ASTIA):
            _, bands = self.run_pass(STRONG, DR400, SOFT, SOFT, film, self.strong['reference'])
            b = self.strong['bands'][film]
            self.assertEqual(bands, b['bounds'] + [v for pair in zip(b['corrections'], b['gains']) for v in pair])
        _, bands = self.run_pass(STRONG, DR400, SOFT, SOFT, PROVIA, self.strong['reference'])
        self.assertEqual(bands, [0xa5] * 4 + [-23131, 0xa5a5] * 5)


if __name__ == '__main__':
    unittest.main()
