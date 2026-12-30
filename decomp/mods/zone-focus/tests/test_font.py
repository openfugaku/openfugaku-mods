"""The readout's glyph mask, table and compositor.

The build used to bake the sheet into two A,B,G,R images, one per ink (white and
amber). It now stores one 8-bit coverage mask (gen_font.py) and tints it while
compositing the line (zone_font.c). These checks hold that substitution to the
same pixels: the compositor's output is compared byte for byte with the sheet
tinted the way modassets.py tinted it, and the committed generated file must
match a fresh generation.
"""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from PIL import Image

MOD = Path(__file__).resolve().parents[1]
SHEET = MOD / 'assets/glyphs.png'
TABLE = MOD / 'assets/glyphs.json'
WHITE, AMBER = 0xfafafa, 0xf5b942


def tinted_line(text, rgb):
    """The line as the old per-ink images composited it: coverage from the
    sheet's alpha, B, G, R from the tint."""
    table = json.loads(TABLE.read_text())
    glyphs = {g['ch']: g for g in table['glyphs']}
    alpha = Image.open(SHEET).convert('RGBA').getchannel('A')
    height = int(table['height'])
    pen, width = 0, 0
    placed = []
    for ch in text:
        glyph = glyphs.get(ch)
        if glyph is None:
            continue
        placed.append((pen, glyph))
        pen += int(glyph['advance'])
        width = max(width, pen + int(glyph['width']))
    line = [(0, 0, 0, 0)] * (width * height)
    for x, glyph in placed:
        for row in range(height):
            for column in range(int(glyph['width'])):
                coverage = alpha.getpixel((int(glyph['x']) + column, row))
                index = row * width + x + column
                if coverage > line[index][0]:
                    line[index] = (coverage, rgb & 0xff, (rgb >> 8) & 0xff, (rgb >> 16) & 0xff)
    return width, height, pen, b''.join(bytes(pixel) for pixel in line)


def run_driver(text, rgb):
    output = MOD / 'out/tests/font'
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as directory:
        executable = Path(directory) / 'font'
        subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                        '-I', str(MOD), '-I', str(MOD.parent / 'include'),
                        '-I', str(MOD.parent / 'lib/focus/include'), '-I', str(MOD.parent / 'lib/lifetime/include'),
                        str(MOD / 'zone_font.c'), str(MOD / 'zone_font.generated.c'),
                        str(MOD / 'tests/font_driver.c'),
                        '-o', str(executable)], check=True, timeout=60)
        result = subprocess.run([str(executable), text, f'{rgb:06x}'], check=True,
                                timeout=30, capture_output=True)
    header, _, pixels = result.stdout.partition(b'\n')
    ok, width, height, stride, advance = (int(value) for value in header.split())
    return ok, width, height, stride, advance, pixels


class Font(unittest.TestCase):
    def test_generated_file_is_current(self):
        subprocess.run([sys.executable, str(MOD / 'gen_font.py'), '--check'], check=True, timeout=60)

    def test_same_pixels_as_the_tinted_sheet(self):
        for text in ('H 2.2m > 1.1m - ~', '~ HYPERFOCAL 2.2m', '1.5m > 0.88m - 4.8m', '99.9m > 0.30m - 12m'):
            for rgb in (WHITE, AMBER):
                ok, width, height, stride, advance, pixels = run_driver(text, rgb)
                self.assertEqual(ok, 1, text)
                expected_width, expected_height, expected_pen, expected = tinted_line(text, rgb)
                self.assertEqual((width, height), (expected_width, expected_height), text)
                self.assertEqual(advance, expected_pen, text)
                self.assertGreaterEqual(stride, width)
                rows = b''.join(pixels[row * stride * 4:(row * stride + width) * 4]
                                for row in range(height))
                self.assertEqual(rows, expected, f'{text} ink {rgb:06x}')

    def test_inks_differ_only_in_colour(self):
        _, _, _, _, _, white = run_driver('H 2.2m', WHITE)
        _, _, _, _, _, amber = run_driver('H 2.2m', AMBER)
        self.assertEqual(len(white), len(amber))
        self.assertEqual([pixel[0] for pixel in zip(white[0::4], amber[0::4])],
                         [coverage for coverage in white[0::4]])


if __name__ == '__main__':
    unittest.main()
