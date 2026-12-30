"""Shape & Aspect artwork geometry; host only, no camera I/O."""
from hashlib import sha256
import importlib.util
from pathlib import Path
import unittest
import unittest.mock

DIRECTORY = Path(__file__).resolve().parents[1]
ROOT = DIRECTORY.parents[2]
from tools.gvff import GVFF

spec = importlib.util.spec_from_file_location('shape_icons', DIRECTORY.parent/'lib/framing/icons.py')
icons = importlib.util.module_from_spec(spec)
spec.loader.exec_module(icons)


def points(vector):
    for path in vector.paths:
        c = path.coordinates
        yield from zip(c[::2], c[1::2])


RATIO_BADGES = {'shape_aspect_'+r+'_icon' for r in icons.RATIOS}


class IconTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # Every resource is drawn: building them must not read firmware.
        import tools.fdl
        import tools.gvff

        def refuse(*_args, **_kwargs):
            raise AssertionError('artwork generation read firmware')
        with unittest.mock.patch.object(tools.fdl, 'stock_firmware', refuse), \
                unittest.mock.patch.object(tools.gvff, 'catalog', refuse):
            cls.resources = dict(icons.resources())

    def test_resources_round_trip_with_palette_key_paints(self):
        for name, vector in self.resources.items():
            with self.subTest(name=name):
                blob = vector.serialize()
                self.assertEqual(GVFF.parse(blob).serialize(), blob)
                # Black ink key, plus the white background key for knockouts.
                self.assertIn(len(vector.paints), (1, 2))
                for path in vector.paths:
                    self.assertTrue({path.words[3], path.words[4]} <= set(range(len(vector.paints))))
                    if name not in RATIO_BADGES and path.words[0] & 2:
                        self.assertEqual(path.segments[-1], 0)  # filled shapes close; open golden spiral strokes do not

    def test_ratio_badges_have_the_ratio_shape_within_dr400_bounds(self):
        for ratio in icons.RATIOS:
            with self.subTest(ratio=ratio):
                vector = self.resources['shape_aspect_'+ratio+'_icon']
                self.assertEqual(vector.size, icons.VALUE_SIZE)
                # One even-odd path: the box, then the numerals cut out of it.
                (badge,) = vector.paths
                self.assertEqual(badge.words[6], icons.OUTLINE)
                self.assertEqual((badge.words[3], badge.words[4]), (icons.INK, icons.INK))
                self.assertEqual(badge.segments[:5], bytes((2, 4, 4, 4, 0)))
                xs, ys = badge.coordinates[0:8:2], badge.coordinates[1:8:2]
                width, height = max(xs) - min(xs), max(ys) - min(ys)
                across, down = (int(v) for v in ratio.split('_'))
                self.assertAlmostEqual(width / height, across / down, places=4)
                self.assertTrue(width <= 76 + 1e-4 and height <= 40 + 1e-4)
                self.assertTrue(abs(width - 76) < 1e-4 or abs(height - 40) < 1e-4)  # largest that fits
                self.assertAlmostEqual(min(xs) + max(xs), icons.VALUE_SIZE[0], delta=1e-4)
                self.assertAlmostEqual(min(ys) + max(ys), 48, delta=1e-4)  # centered on rows 4..44
                # Numerals inside the box margin.
                nx, ny = badge.coordinates[8::2], badge.coordinates[9::2]
                margin = icons.BOX_MARGIN - 1e-6
                self.assertTrue(min(nx) >= min(xs) + margin and max(nx) <= max(xs) - margin)
                self.assertTrue(min(ny) >= min(ys) + margin and max(ny) <= max(ys) - margin)

    def test_values_are_set_in_the_drawn_numerals(self):
        glyphs = icons.numeral_glyphs()
        self.assertEqual(set(glyphs), set('0123456789:.'))
        vector = self.resources['shape_aspect_65_24_icon']
        expected = b''.join(glyphs[c][0] for c in '65:24')
        self.assertEqual(vector.paths[0].segments[5:], expected)

    def test_numerals_are_distinct_and_solid_at_lcd_size(self):
        from tools.gvff import render
        glyphs = icons.numeral_glyphs()
        masks = set()
        for char in '0123456789':
            segments, pts = glyphs[char]
            left = min(x for x, _ in pts)
            coordinates = [v for x, y in pts for v in (x - left + 1, 25 - y)]
            vector = icons.vector([icons.path(segments, coordinates, icons.OUTLINE)], 14, 26)
            alpha = render(vector, scale=1, background=(0, 0, 0, 0)).getchannel('A')
            mask = alpha.point(lambda v: 255 if v >= 128 else 0).tobytes()
            self.assertGreater(mask.count(255), 40, char)
            masks.add(mask)
        self.assertEqual(len(masks), 10)

    def test_surround_pictograms_fit_the_value_frame(self):
        x, y, w, h = icons.FRAME
        for style in ('black', 'semi_transparent', 'line'):
            with self.subTest(style=style):
                vector = self.resources['shape_surround_'+style+'_icon']
                self.assertEqual(vector.size, icons.VALUE_SIZE)
                for px, py in points(vector):
                    self.assertTrue(x-1e-6 <= px <= x+w+1e-6 and 48-y-h-1e-6 <= py <= 48-y+1e-6)

    def test_setting_icons_fill_the_stock_row_box(self):
        # Native icon-glyph box: 40x30 cell, ink 39 wide from x 0, 30 tall.
        for name in ('shape_aspect_icon', 'shape_surround_icon'):
            with self.subTest(name=name):
                vector = self.resources[name]
                self.assertEqual(vector.size, icons.ICON_SIZE)
                xs, ys = zip(*points(vector))
                self.assertEqual((min(xs), max(xs)), (0, 39))
                self.assertTrue(0 <= min(ys) and max(ys) <= 30)
                self.assertAlmostEqual(min(ys) + max(ys), 30)  # centered in the 30-unit box

    def test_golden_ratio_resource_is_unchanged(self):
        self.assertEqual(sha256(icons.golden_grid().serialize()).hexdigest(),
                         'ee884bd470434a554212e9dd6a2745a9302f348f1696d2cf0e84dbb04d96c21f')


if __name__ == '__main__':
    unittest.main()
