"""Compile the production depth-of-field math on the host and check it against
floating-point formulas, known hyperfocal distances and the text formats."""
import math
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

MOD = Path(__file__).resolve().parents[1]
MATH = MOD.parent / 'lib/hyperfocal-distance'
LENS = MOD.parent / 'lib/focus/exr2/preset'
F = 18.5


def lens_distance(pulses):
    """snap-focus's lens model: pulses = -119 + 267 f^2 / (u - f), in mm."""
    return math.inf if pulses <= -119 else F + 267 * F * F / (pulses + 119)


def hyperfocal(n, coc):
    return F * F / (n * coc) + F


def zone(focus, n, coc):
    h = hyperfocal(n, coc)
    if focus == math.inf:
        return h - F, math.inf
    near = focus * (h - F) / (h + focus - 2 * F)
    far = math.inf if focus >= h else focus * (h - F) / (h - focus)
    return near, far


def run_driver():
    output = MOD / 'out/tests/host'
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as directory:
        executable = Path(directory) / 'dof'
        subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror', '-I', str(MOD), '-I', str(MATH / 'include'),
                        '-I', str(LENS), '-I', str(MOD.parent / 'lib/hyperfocal/include'),
                        str(MATH / 'depth_of_field.c'), str(MOD / 'readout.c'), str(LENS / 'fixed_lens.c'), str(MOD / 'tests/driver.c'),
                        '-o', str(executable)],
                       check=True, timeout=60)
        return subprocess.run([str(executable)], check=True, timeout=30, capture_output=True, text=True).stdout.splitlines()


class Dof(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lines = run_driver()
        cls.cases = [line for line in cls.lines if line[0] not in 'mc']

    def test_known_values(self):
        by = {tuple(map(int, line.split('|')[0].split()[:3])): line.split('|')[0].split() for line in self.cases}
        # 18.5 mm f/8, 0.02 mm: 2.157 m (2.1-2.2 m); f/2.8: 6.13 m; f/16, 0.015 mm: 1.445 m.
        self.assertEqual(int(by[(-119, 800, 20)][6]), 2158)
        self.assertEqual(int(by[(-119, 280, 20)][6]), 6130)
        self.assertEqual(int(by[(-119, 1600, 15)][6]), 1445)
        # Focused at infinity the near limit is the hyperfocal distance (less f).
        self.assertEqual(int(by[(-119, 800, 20)][4]), 2139)
        self.assertEqual(int(by[(-119, 800, 20)][5]), 0)
        # Lens positions of the MF SNAP FOCUS distances.
        self.assertEqual([int(by[(p, 800, 20)][3]) for p in (206, -26, -57, -73, -82, -93, -101)],
                         [round(lens_distance(p)) for p in (206, -26, -57, -73, -82, -93, -101)])

    def test_matches_floating_point(self):
        for line in self.cases:
            head = line.split('|')[0].split()
            pulses, n100, coc, focus, near, far, hyper, at = (int(v) for v in head)
            n = n100 / 100
            coc_mm = coc / 1000
            expected_focus = lens_distance(pulses)
            if expected_focus >= 100000:
                expected_focus = math.inf
            self.assertEqual(focus, 0 if expected_focus == math.inf else round(expected_focus), line)
            h = hyperfocal(n, coc_mm)
            self.assertLessEqual(abs(hyper - h), 1, line)
            # The zone is computed from the reported (rounded) focus distance.
            e_near, e_far = zone(focus if focus else math.inf, n, coc_mm)
            self.assertLessEqual(abs(near - e_near), 2, line)
            if e_far == math.inf or e_far >= 100000:
                self.assertEqual(far, 0, line)
            else:
                self.assertLessEqual(abs(far - e_far), max(2, e_far * 0.0005), line)
            if abs(focus - h) > 0.002 * h and focus:
                self.assertEqual(bool(at), 0.94 * h <= focus <= 1.06 * h, line)
            if abs(focus - h) < 0.01 * h:
                self.assertTrue(at, line)

    def test_ordering(self):
        for line in self.cases:
            pulses, n100, coc, focus, near, far, hyper, at = (int(v) for v in line.split('|')[0].split())
            if focus:
                self.assertLessEqual(near, focus, line)
                self.assertTrue(far == 0 or far >= focus, line)

    def test_readout_text(self):
        texts = {tuple(map(int, line.split('|')[0].split()[:3])): line.split('|')[1:] for line in self.cases}
        self.assertEqual(texts[(-26, 800, 20)], ['1.0m > 0.69m - 1.9m', '3.3ft > 2.3ft - 6.1ft'])
        self.assertEqual(texts[(-57, 800, 20)][0], '1.5m > 0.88m - 4.8m')
        self.assertEqual(texts[(-93, 800, 20)][0], '3.5m > 1.3m - ~')
        # SET HYPERFOCAL at f/8 aims at -77 pulses (2.19 m): H marker, far limit infinity.
        self.assertEqual(texts[(-77, 800, 20)][0], 'H 2.2m > 1.1m - ~')
        self.assertEqual(texts[(-119, 800, 20)], ['~ HYPERFOCAL 2.2m', '~ HYPERFOCAL 7.1ft'])

    def test_distance_formats(self):
        formats = {int(line.split('|')[0].split()[1]): line.split('|')[1:] for line in self.lines if line[0] == 'm'}
        self.assertEqual(formats[300][:2], ['0.30m', '1.0ft'])
        self.assertEqual(formats[449][0], '0.45m')
        self.assertEqual(formats[995][0], '1.0m')
        self.assertEqual(formats[1500][:2], ['1.5m', '4.9ft'])
        self.assertEqual(formats[9949][0], '9.9m')
        self.assertEqual(formats[9950][0], '10m')
        self.assertEqual(formats[12400][:2], ['12m', '41ft'])
        self.assertEqual(formats[99499][0], '99m')
        self.assertEqual(formats[99500][:2], ['~', '326ft'])
        self.assertEqual(formats[0][:2], ['~', '~'])
        self.assertEqual(formats[3047][1], '10ft')
        self.assertEqual(formats[100580][:2], ['~', '~'])

    def test_scale_and_crop(self):
        scale = {int(line.split('|')[0].split()[1]): int(line.split('|')[3]) for line in self.lines if line[0] == 'm'}
        self.assertEqual(scale[300], 0)
        self.assertEqual(scale[0], 240)
        self.assertEqual(scale[99500], 240)
        self.assertTrue(scale[300] < scale[449] < scale[995] < scale[1500] < scale[9949] < scale[12400] < 240)
        crop = [line for line in self.lines if line.startswith('coc')][0].split()[1:]
        self.assertEqual(crop, ['20', '16', '11', '1'])


if __name__ == '__main__':
    unittest.main()
