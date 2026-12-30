"""Check native-cell geometry and primary-palette artwork before linking."""
from dataclasses import replace
import importlib.util
from pathlib import Path
import unittest

from tools.contact_sheet import ink_box
from tools.gvff import GVFF, Paint, render

DIRECTORY = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('jpeg_ultra_fine_icons', DIRECTORY / 'icons.py')
icons = importlib.util.module_from_spec(spec)
spec.loader.exec_module(icons)


class UltraFineArtworkTests(unittest.TestCase):
    def test_q_value_fills_stock_ink_rows_and_is_centered(self):
        vector = icons.q_wordmark()
        self.assertEqual(vector.size, (80, 48))
        image = render(vector, scale=4, background=(1, 1, 1, 1))
        left, top, right, bottom = ink_box(image)
        # Native X-E2 row reference: 42 LCD rows, centered in the 48-row cell.
        self.assertAlmostEqual(top / 4, 3, delta=.25)
        self.assertAlmostEqual((bottom + 1) / 4, 45, delta=.25)
        self.assertAlmostEqual((left + right + 1) / 8, 40, delta=.25)
        # Both words occupy the shared full-width cap grid, separated by
        # a clear line gap. The old isolated U left most of this width empty.
        for top, bottom in ((16, 88), (104, 176)):
            row = image.crop((0, top, 320, bottom))
            x0, _, x1, _ = ink_box(row)
            self.assertGreater((x1 - x0 + 1) / 4, 72)
            self.assertAlmostEqual((x0 + x1 + 1) / 8, 40, delta=.25)
        self.assertEqual(image.crop((0, 88, 320, 104)).convert('L').getextrema(),
                         (255, 255))

    def test_q_value_draws_no_stock_artwork(self):
        # #188: the Q wordmark and its derived message are drawn by us.
        def refuse():
            raise AssertionError('reads stock artwork')
        icons.q_wordmark()
        icons.fitted_wordmark(60, 30)

    def test_q_fine_counters_and_gaps_are_open(self):
        image = render(icons.q_wordmark(), scale=8, background=(1, 1, 1, 1))
        # FINE spans an 84-unit grid at the same scale as ULTRA's cap rows.
        sx, sy = 73.5 / 84, 17.5 / 40
        y = lambda v: round((26.25 + v*sy)*8)
        x = lambda v: round((3.25 + v*sx)*8)
        blank = image.getpixel((0, 0))
        # F between its arms, gap F|I, inside N, E between its arms.
        for px, py in ((13, 11), (22, 20), (43, 30), (77, 11), (77, 28)):
            self.assertEqual(image.getpixel((x(px), y(py))), blank, (px, py))
        # F and E stems and the I.
        for px, py in ((3, 20), (27, 20), (67, 20)):
            self.assertNotEqual(image.getpixel((x(px), y(py))), blank, (px, py))

    def test_q_r_counter_is_open_in_both_palette_directions(self):
        vector = icons.q_wordmark()
        # R starts after U/L/T on the 141-unit grid icons/ultra_fine_q.svg was drawn on.
        sx = 73.5 / 141
        counter = (round((3.25 + (26+4+20+4+24+4+12)*sx)*8),
                   round((4.25 + 10*17.5/40)*8))
        stem = (round((3.25 + (26+4+20+4+24+4+3)*sx)*8), counter[1])
        for background in ((1,1,1,1),(0,0,0,1)):
            color = 1 - background[0]
            words = vector.paints[0].words.copy()
            words[2:5] = [icons.word(color)]*3
            styled = replace(vector, paints=[Paint(words)])
            image = render(styled, scale=8, background=background)
            self.assertEqual(image.getpixel(counter), image.getpixel((0,0)))
            self.assertNotEqual(image.getpixel(stem), image.getpixel((0,0)))

    def test_sidebar_u_fills_the_stock_f_cap_rows_and_palette(self):
        vector = icons.resources()['jpeg_ultra_fine_sidebar']
        self.assertEqual(vector.size, (36, 36))
        _, top, _, bottom = ink_box(render(vector, scale=4, background=(1, 1, 1, 1)))
        # icons/ultra_fine_sidebar.svg rows 8..30, as stock F 0xff00040d.
        self.assertAlmostEqual(top / 4, 8, delta=.5)
        self.assertAlmostEqual((bottom + 1) / 4, 30, delta=.5)
        for name, vector in icons.resources().items():
            self.assertEqual(GVFF.parse(vector.serialize()).serialize(), vector.serialize(), name)
            self.assertEqual(len(vector.paints), 1, name)
            self.assertEqual(vector.paints[0].parameters[:4], (0, 0, 0, 1), name)

    def test_artwork_reads_no_firmware(self):
        # #188: every resource is compiled from icons/*.svg, the RAW
        # badges included.
        import tools.fdl
        original = tools.fdl.stock_firmware
        def refuse(*_):
            raise AssertionError('reads stock artwork')
        tools.fdl.stock_firmware = refuse
        try:
            names = set(icons.resources())
        finally:
            tools.fdl.stock_firmware = original
        self.assertLessEqual({'jpeg_ultra_fine_raw_q', 'jpeg_ultra_fine_raw_sidebar'}, names)
        source = (DIRECTORY / 'icons.py').read_text()
        for word in ('stock_firmware', 'catalog', 'fdl'):
            self.assertNotIn(word, source)

    def test_size_badges_cut_their_letter_and_draw_the_u(self):
        blank = (255, 255, 255)
        for name in ('s', 'm', 'l'):
            vector = icons.resources()['jpeg_ultra_fine_size_' + name]
            self.assertEqual(vector.size, (60, 30))
            image = render(vector, scale=4, background=(1, 1, 1, 1)).convert('RGB')
            # Plate solid at its left edge, a cut letter inside, U on the right.
            self.assertNotEqual(image.getpixel((round(3/1.125*4), 60)), blank, name)
            row = [image.getpixel((x, 4*20)) for x in range(round(4/1.125*4), round(30/1.125*4))]
            self.assertIn(blank, row, name)
            u = ink_box(image.crop((round(40/1.125*4), 0, 240, 120)))
            self.assertIsNotNone(u, name)
            self.assertAlmostEqual(u[1] / 4, 4, delta=.5)
            self.assertAlmostEqual((u[3] + 1) / 4, 26, delta=.5)

    def test_raw_badges_cut_raw_and_stand_apart_from_the_u(self):
        ink = lambda image, x, y: image.getpixel((round(x/1.125*8), round(y*8)))[0] < 128
        q = render(icons.resources()['jpeg_ultra_fine_raw_q'], scale=8, background=(1, 1, 1, 1)).convert('RGB')
        self.assertEqual(q.size, (640, 384))
        # Badge edge, R's cut stem and its filled counter, the gap, U's stem and mouth.
        for (x, y), expected in {(4, 24): True, (9.5, 30): False, (14, 18): True, (64.5, 24): False,
                                 (70, 20): True, (76.5, 14): False}.items():
            self.assertEqual(ink(q, x, y), expected, (x, y))
        side = render(icons.resources()['jpeg_ultra_fine_raw_sidebar'], scale=8, background=(1, 1, 1, 1)).convert('RGB')
        self.assertEqual(side.size, (288, 288))
        for (x, y), expected in {(3, 10): True, (6.5, 14): False, (10, 29): True, (17.5, 29): False,
                                 (22, 27): True, (27, 26): False}.items():
            self.assertEqual(ink(side, x, y), expected, (x, y))

    def test_quality_plate_and_wordmark_do_not_touch(self):
        vector = icons.resources()['jpeg_ultra_fine_quality']
        self.assertEqual(vector.size, (140, 48))
        image = render(vector, scale=4, background=(1, 1, 1, 1))
        # Plate ends at 50 px (44.4 units); lettering starts after 57 units.
        gap = image.crop((round(45.5*4), 0, round(58*4), 192)).convert('L').getextrema()
        self.assertEqual(gap, (255, 255))


if __name__ == '__main__':
    unittest.main()
