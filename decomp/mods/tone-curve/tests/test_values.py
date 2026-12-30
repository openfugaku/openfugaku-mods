"""TONE CURVE value mapping, row text and scale geometry, compiled on the host."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

MOD = Path(__file__).resolve().parents[1]


class Values(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory()
        executable = Path(cls.directory.name)/'values'
        subprocess.run([os.environ.get('CC') or shutil.which('cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                        '-I', str(MOD), str(MOD/'values.c'),
                        str(MOD/'tests/driver.c'), '-o', str(executable)], check=True)
        output = subprocess.run([str(executable)], capture_output=True, text=True, check=True).stdout
        cls.lines = [line.split() for line in output.splitlines()]

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def rows(self, name):
        return [line[1:] for line in self.lines if line[0] == name]

    def test_stock_index_order(self):
        # The stock option list runs +2 .. -2; out-of-range indices clamp.
        self.assertEqual(self.rows('from_index'), [[str(i),str(max(-4,min(4,2*(2-i))))] for i in range(-1,6)])
        self.assertEqual(self.rows('to_index'), [[str(v),str(0 if v>4 else 2-int(max(-4,v)/2))] for v in range(-5,10)])

    def test_steps_stop_at_the_ends(self):
        # Past +2 only with tone-steps (max 8); without it the step stops at +2.
        self.assertEqual(self.rows('step'),[[str(v),str(min(4,v+1)),str(min(4,max(-4,v-1))),str(min(8,v+1))] for v in range(-4,9)])

    def test_text(self):
        self.assertEqual([r[1] for r in self.rows('format')], ['-2','-2','-1.5','-1','-0.5','0','+0.5','+1','+1.5','+2','+2.5','+3','+3.5','+4','+4'])
        self.assertEqual([r[0] for r in self.rows('row')], ['H+1', 'H0', 'H-2'])
        self.assertEqual([line[2:] for line in self.lines if line[0] == 'row'], [['S-1'], ['S+2'], ['S0']])

    def test_scale(self):
        for name in ('tick', 'tick8'):
            self.ticks(name)
        self.assertEqual(int(self.rows('tick8')[-1][1]), int(self.rows('tick')[-1][1]), 'the maximum is at the top')
        left, right = map(int, self.rows('columns')[0])
        self.assertLess(left, 320)
        self.assertGreater(right, 320)

    def ticks(self, name):
        ticks = [int(r[1]) for r in self.rows(name)]
        self.assertEqual(ticks, sorted(ticks, reverse=True), 'higher values are higher on the scale')
        self.assertLessEqual(max(abs(b-a) for a,b in zip(ticks,ticks[1:]))-min(abs(b-a) for a,b in zip(ticks,ticks[1:])),1,'equal half steps within pixel rounding')


if __name__ == '__main__':
    unittest.main()
