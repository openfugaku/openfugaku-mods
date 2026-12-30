"""Host tests for lib/film-border: geometry across aspect ratios, exact pixel
ownership (only the border changes), colors, sprocket holes, edge printing and
golden hashes of the drawn frames."""
import ctypes as ct
import hashlib
import json
from pathlib import Path
import unittest

import numpy as np

from decomp.mods.lib.film_border.tests import film_border_host

GOLDEN = Path(__file__).resolve().parent/'golden.json'
SIZES = {
    '3:2 L': (4896, 3264), '16:9 L': (4896, 2760), '1:1 L': (3264, 3264), '5:4 L': (4080, 3264),
    '65:24 L': (4896, 1808), '3:2 M': (3456, 2304), '3:2 S': (2496, 1664), 'preview': (1920, 1280),
}
SMALL = (2496, 1664)


def picture(width, height, seed=1):
    rng = np.random.default_rng(seed)
    gradient = np.linspace(40, 215, width, dtype=np.float64)[None, :, None]*np.ones((height, 1, 3))
    rgb = np.clip(gradient+rng.normal(0, 6, (height, width, 3)), 0, 255).astype(np.uint8)
    return film_border_host.pack(rgb)


class Border(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dll = film_border_host.build()

    def test_indexed_font_matches_uncompressed_pixels_for_every_glyph(self):
        indexed = film_border_host.build(indexed_font=True)
        glyphs = b" 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-./:+'#&()!\x01"
        width, height = 2400, 96
        initial = np.full((height, width * 2), 0xa7, np.uint8)
        for cap, y in ((13, 0), (26, 2), (39, 48)):
            with self.subTest(cap=cap):
                reference, packed = initial.copy(), initial.copy()
                for data, dll in ((reference, self.dll), (packed, indexed)):
                    raster = film_border_host.Raster(dll, data.ctypes.data, width, height, width * 2)
                    dll.FM_Border_smooth_text(ct.byref(raster), 3, y, glyphs,
                                               cap, width - 1, 0x3befdce4, 193)
                self.assertFalse(np.array_equal(reference, initial))
                np.testing.assert_array_equal(packed, reference)

    def test_no_glyph_is_cut_at_the_bottom_of_its_cell(self):
        cols = (ct.c_ubyte*49).in_dll(self.dll, 'FM_Border_smooth_cols')
        offsets = (ct.c_ushort*49).in_dll(self.dll, 'FM_Border_smooth_offset')
        data = (ct.c_ubyte*sum(32*c for c in cols)).in_dll(self.dll, 'FM_Border_smooth_data')
        for index, (width, offset) in enumerate(zip(cols, offsets)):
            self.assertFalse(any(data[offset+31*width:offset+32*width]), index)

    def test_words_are_the_documented_rgb(self):
        for name, style in zip(film_border_host.STYLE_NAMES, range(5)):
            _, lay = film_border_host.layout(self.dll, style, 640, 480)
            expected = film_border_host.RGB[name]
            if name != 'conversion':
                self.assertEqual(lay.ground, film_border_host.word(expected['ground']), name)
            if 'ink' in expected:
                self.assertEqual(lay.ink, film_border_host.word(expected['ink']), name)
                self.assertEqual(lay.hole_color, film_border_host.word(expected['hole']), name)

    def test_geometry_every_aspect_ratio(self):
        for label, (w, h) in SIZES.items():
            for style in range(4):
                status, l = film_border_host.layout(self.dll, style, w, h)
                where = (label, style)
                self.assertEqual(status, 0, where)
                for v in (l.top, l.bottom, l.left, l.right):
                    self.assertEqual(v % 2, 0, where)
                self.assertLess(l.left+l.right, w//4, where)
                self.assertLess(l.top+l.bottom, h//2, where)
                if style in (film_border_host.NEGATIVE, film_border_host.SLIDE):
                    self.assertEqual(l.top, l.bottom, where)
                    self.assertGreater(l.hole_count, 8, where)
                    last = l.hole_x+(l.hole_count-1)*l.hole_pitch+l.hole_w
                    self.assertLessEqual(last, w-l.left, where)
                    self.assertGreaterEqual(l.hole_x, l.left, where)
                    self.assertLess(l.hole_y+l.hole_h, l.top, where)
                    self.assertGreater(l.text_scale, 0, where)
                    self.assertGreater(l.text_limit, 24, where)
                if style == film_border_host.INSTANT:
                    self.assertGreater(l.bottom, 3*l.top, where)
                    self.assertEqual(l.left, l.top, where)
                if style == film_border_host.THIN:
                    self.assertTrue(l.top == l.bottom == l.left == l.right, where)

    def test_refuses_tiny_and_odd(self):
        self.assertEqual(film_border_host.layout(self.dll, 0, 100, 100)[0], -22)
        self.assertEqual(film_border_host.layout(self.dll, 0, 4895, 3264)[0], -22)
        self.assertEqual(film_border_host.layout(self.dll, 9, 4896, 3264)[0], -22)

    def test_only_the_border_changes(self):
        for label in ('3:2 L', '1:1 L', '65:24 L', '3:2 S', 'preview'):
            w, h = SIZES[label]
            p = picture(w, h)
            for style in range(4):
                # Row padding and a 16-byte start (RAW+JPEG's plane sits 16 bytes into a cache line).
                out, l, buffer, status = film_border_host.draw(self.dll, p, style, 'TOP', 'BOTTOM', padding=32, offset=16)
                self.assertEqual(status, 0)
                self.assertTrue(np.all(buffer[:16] == 0xa7))
                interior = (slice(l.top, h-l.bottom), slice(l.left//2, (w-l.right)//2))
                np.testing.assert_array_equal(out[interior], p[interior], (label, style))
                stride = w*2+32
                rows = buffer[16:16+h*stride].reshape(h, stride)
                self.assertTrue(np.all(rows[:, w*2:] == 0xa7), (label, style))
                self.assertTrue(np.all(buffer[16+h*stride:] == 0xa7))
                changed = np.any(out != p, axis=2)
                self.assertTrue(np.all(~changed[interior]))
                if style in (film_border_host.INSTANT, film_border_host.THIN):
                    # Solid ground: every border pixel is exactly the border word.
                    mask = np.ones((h, w//2), bool)
                    mask[interior] = False
                    words = out.view('<u4')[..., 0]
                    self.assertTrue(np.all(words[mask] == l.ground), (label, style))

    def test_sprocket_holes(self):
        w, h = SMALL
        p = picture(w, h)
        for style in (film_border_host.NEGATIVE, film_border_host.SLIDE):
            out, l, _, _ = film_border_host.draw(self.dll, p, style)
            words = out.view('<u4')[..., 0]
            for band_y in (l.hole_y+l.hole_h//2, h-l.hole_y-l.hole_h//2):
                row = words[band_y]
                holes = (row == l.hole_color).astype(np.int8)
                starts = np.flatnonzero(np.diff(np.concatenate([[0], holes])) == 1)
                self.assertEqual(len(starts), l.hole_count)
                np.testing.assert_array_equal(np.diff(starts)*2, l.hole_pitch)
                runs = np.flatnonzero(np.diff(np.concatenate([holes, [0]])) == -1)-starts+1
                np.testing.assert_array_equal(runs*2, l.hole_w)
                # Perforations clear of the sides and symmetric about the center.
                self.assertLessEqual(abs(starts[0]*2-l.left-(w-l.right-(starts[-1]*2+l.hole_w))), 2)
            # Rounded: the top row of a hole is shorter than its middle row.
            top_row = (words[l.hole_y] == l.hole_color).sum()
            mid_row = (words[l.hole_y+l.hole_h//2] == l.hole_color).sum()
            self.assertLess(top_row, mid_row)
            # Nothing but ground, ink and holes in the bands.
            band = words[:l.top]
            self.assertTrue(np.all(np.isin(band, [l.ground, l.ink, l.hole_color])))

    def test_edge_printing(self):
        w, h = SMALL
        p = picture(w, h)
        out, l, _, _ = film_border_host.draw(self.dll, p, film_border_host.NEGATIVE, None, 'PORTRA 400 '+film_border_host.ARROW+' 12A')
        words = out.view('<u4')[..., 0]
        ink = words == l.ink
        self.assertFalse(ink[:l.top].any())
        self.assertTrue(ink[h-l.bottom:].any())
        ys, xs = np.nonzero(ink)
        # The printing is inside the text box: 7 rows of text_scale, 17 characters.
        top = h-l.text_bottom-7*l.text_scale
        self.assertEqual(ys.min(), top)
        self.assertLess(ys.max(), top+7*l.text_scale)
        self.assertGreaterEqual(xs.min()*2, l.text_x)
        self.assertLess(xs.max()*2, l.text_x+17*6*l.text_scale)
        # Case does not matter; unknown characters are blanks.
        again, _, _, _ = film_border_host.draw(self.dll, p, film_border_host.NEGATIVE, None, 'portra 400 '+film_border_host.ARROW+' 12a')
        np.testing.assert_array_equal(out, again)
        blank, _, _, _ = film_border_host.draw(self.dll, p, film_border_host.NEGATIVE, None, '          ')
        unknown, _, _, _ = film_border_host.draw(self.dll, p, film_border_host.NEGATIVE, None, '~~~~~~~~~~')
        np.testing.assert_array_equal(blank, unknown)
        # A string too long for the band is cut at text_limit.
        long_text, _, _, _ = film_border_host.draw(self.dll, p, film_border_host.NEGATIVE, None, 'M'*(l.text_limit+40))
        edge = (long_text.view('<u4')[..., 0] == l.ink)
        self.assertLessEqual(edge.nonzero()[1].max()*2, l.text_x+l.text_limit*6*l.text_scale)
        # No ink without text, and slides print in white.
        none, _, _, _ = film_border_host.draw(self.dll, p, film_border_host.NEGATIVE)
        self.assertFalse((none.view('<u4')[..., 0] == l.ink).any())

    def test_glyphs_are_distinct(self):
        w, h = SMALL
        p = picture(w, h)
        seen = {}
        for ch in '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-./:+\'#&()!'+film_border_host.ARROW:
            out, l, _, _ = film_border_host.draw(self.dll, p, film_border_host.NEGATIVE, None, ch)
            x0, y0 = l.text_x//2, h-l.text_bottom-7*l.text_scale
            cell = (out.view('<u4')[y0:y0+7*l.text_scale, x0:x0+3*l.text_scale, 0] == l.ink)
            key = cell[::l.text_scale, ::l.text_scale//2].tobytes()
            self.assertTrue(cell.any(), ch)
            self.assertNotIn(key, seen, (ch, seen.get(key)))
            seen[key] = ch

    def test_conversion_geometry_every_aspect_ratio(self):
        for label, (w, h) in SIZES.items():
            status, l = film_border_host.layout(self.dll, film_border_host.CONVERSION, w, h)
            self.assertEqual(status, 0, label)
            self.assertEqual((l.left, l.right, l.bleed, l.ground, l.text_scale), (0, 0, 1, 0, 0), label)
            for v in (l.top, l.hole_x, l.hole_y, l.hole_w, l.hole_h, l.hole_pitch, l.text_x, l.smooth_h,
                      l.barcode_x, l.barcode_unit):
                self.assertEqual(v % 2, 0, (label, v))
            # The film's 35 mm width spans the short side: 2.8 x 1.98 mm holes, 0.5 mm corners, 4.75 mm
            # pitch, 2 mm in from the edge.
            mm = min(w, h)/35
            self.assertAlmostEqual(l.hole_w/mm, 2.8, delta=.06, msg=label)
            self.assertAlmostEqual(l.hole_h/mm, 1.98, delta=.06, msg=label)
            self.assertAlmostEqual(l.hole_pitch/mm, 4.75, delta=.06, msg=label)
            self.assertAlmostEqual(l.hole_radius/mm, .5, delta=.06, msg=label)
            self.assertAlmostEqual(l.hole_y/mm, 2.0, delta=.06, msg=label)
            self.assertEqual(l.hole_count, (w+l.hole_pitch-l.hole_w)//l.hole_pitch, label)
            last = l.hole_x+(l.hole_count-1)*l.hole_pitch+l.hole_w
            self.assertLessEqual(last, w, label)
            self.assertLessEqual(abs(l.hole_x-(w-last)), 2, label)
            # The rebate holds capitals 1.6 mm tall; the touched band ends with the holes.
            self.assertAlmostEqual(l.smooth_h/mm, 1.6, delta=.06, msg=label)
            self.assertEqual(l.top, l.bottom, label)
            self.assertEqual(l.top, l.hole_y+l.hole_h, label)
            self.assertGreater(l.text_top, 0, label)
            self.assertLessEqual(l.text_top+l.smooth_h, l.hole_y, label)
            self.assertGreater(l.text_gap, l.smooth_h, label)
            self.assertLess(l.top, h/2, label)
            self.assertTrue(110 <= l.ink_alpha <= 140, label)
        # 3:2 at 2400 x 1600: 1600 px = 35 mm.
        _, l = film_border_host.layout(self.dll, film_border_host.CONVERSION, 2400, 1600)
        self.assertEqual((l.hole_w, l.hole_h, l.hole_pitch, l.hole_y, l.hole_count), (128, 90, 216, 90, 11))
        # Every aspect ratio uses the short side: 16:9 and 3:2 of the same height share their holes.
        _, a = film_border_host.layout(self.dll, film_border_host.CONVERSION, 4896, 2760)
        _, b = film_border_host.layout(self.dll, film_border_host.CONVERSION, 4140, 2760)
        self.assertEqual((a.hole_w, a.hole_pitch, a.hole_y), (b.hole_w, b.hole_pitch, b.hole_y))

    def test_conversion_leaves_everything_but_holes_and_print_to_the_picture(self):
        for label in ('3:2 L', '1:1 L', '16:9 L', '3:2 S', 'preview'):
            w, h = SIZES[label]
            p = picture(w, h)
            out, l, buffer, status = film_border_host.draw(self.dll, p, film_border_host.CONVERSION, '12  '+film_border_host.ARROW+'  12A',
                                               'CLASSIC CHROME  12A '+film_border_host.ARROW+film_border_host.ITEM+'C3 STREET  12A '+film_border_host.ARROW,
                                               padding=32, offset=16, barcode=12)
            self.assertEqual(status, 0)
            self.assertTrue(np.all(buffer[:16] == 0xa7))
            middle = slice(l.top, h-l.bottom)
            np.testing.assert_array_equal(out[middle], p[middle], label)
            stride = w*2+32
            rows = buffer[16:16+h*stride].reshape(h, stride)
            self.assertTrue(np.all(rows[:, w*2:] == 0xa7), label)
            self.assertTrue(np.all(buffer[16+h*stride:] == 0xa7), label)
            words, source = out.view('<u4')[..., 0], p.view('<u4')[..., 0]
            # Below the rebate, outside the holes, the picture shows through.
            for y in list(range(l.hole_y, l.top, 5))+list(range(h-l.top, h-l.hole_y, 5)):
                outside = words[y] != l.hole_color
                np.testing.assert_array_equal(words[y][outside], source[y][outside], (label, y))
            # Nothing is printed left of the margin or right of it, in the rebate rows.
            for rows_ in (slice(0, l.hole_y), slice(h-l.hole_y, h)):
                np.testing.assert_array_equal(out[rows_, :l.text_x//2], p[rows_, :l.text_x//2], label)
                np.testing.assert_array_equal(out[rows_, (w-l.text_x)//2:], p[rows_, (w-l.text_x)//2:], label)

    def test_conversion_holes_are_opaque_black_and_rounded(self):
        w, h = SMALL
        for value in (180, 12):                 # over a bright and a dark picture
            p = film_border_host.pack(np.full((h, w, 3), value, np.uint8))
            out, l, _, _ = film_border_host.draw(self.dll, p, film_border_host.CONVERSION)
            words = out.view('<u4')[..., 0]
            for y in (l.hole_y+l.hole_h//2, h-l.hole_y-l.hole_h//2):
                holes = (words[y] == l.hole_color).astype(np.int8)
                starts = np.flatnonzero(np.diff(np.concatenate([[0], holes])) == 1)
                self.assertEqual(len(starts), l.hole_count)
                np.testing.assert_array_equal(np.diff(starts)*2, l.hole_pitch)
                runs = np.flatnonzero(np.diff(np.concatenate([holes, [0]])) == -1)-starts+1
                np.testing.assert_array_equal(runs*2, l.hole_w)
            self.assertLess((words[l.hole_y] == l.hole_color).sum(), (words[l.hole_y+l.hole_h//2] == l.hole_color).sum())
            # Luma 0 and neutral chroma: exactly black, never grey.
            self.assertEqual(l.hole_color, film_border_host.word((0, 0, 0)))
            inside = film_border_host.unpack(out)[l.hole_y+l.hole_h//2, l.hole_x+4]
            np.testing.assert_array_equal(inside, [0, 0, 0], value)
            self.assertNotEqual(words[l.hole_y, l.hole_x//2], l.hole_color, 'the corner is picture')

    def test_conversion_print_is_translucent_cream_over_the_picture(self):
        w, h = SMALL
        ground = film_border_host.pack(np.full((h, w, 3), 90, np.uint8))
        out, l, _, _ = film_border_host.draw(self.dll, ground, film_border_host.CONVERSION, '12', 'CLASSIC CHROME  12A')
        words, base = out.view('<u4')[..., 0], int(ground.view('<u4')[0, 0, 0])
        ink = l.ink

        def mixed(a):
            return sum((((base >> k & 255)*(256-a)+(ink >> k & 255)*a+128) >> 8) << k for k in range(0, 32, 8))
        zone = np.concatenate([words[:l.hole_y].ravel(), words[h-l.hole_y:].ravel()])
        values = np.unique(zone)
        luma = values & 255
        # Anti-aliased: many coverage levels between the picture and the translucent cream, none beyond.
        self.assertGreater(len(values), 8)
        self.assertEqual(luma.min(), base & 255)
        self.assertEqual(luma.max(), mixed(l.ink_alpha) & 255)
        self.assertLess(luma.max(), ink & 255)
        self.assertGreater(luma.max(), (base & 255)+25)
        self.assertEqual(l.ink, film_border_host.word((250, 240, 215)))

    def test_conversion_barcode(self):
        w, h = SMALL
        ground = film_border_host.pack(np.full((h, w, 3), 90, np.uint8))
        for seed in (12, 13):
            coded, l, _, _ = film_border_host.draw(self.dll, ground, film_border_host.CONVERSION, barcode=seed)
            bare, _, _, _ = film_border_host.draw(self.dll, ground, film_border_host.CONVERSION)       # the holes alone
            changed = np.argwhere(np.any(coded != bare, axis=2))
            self.assertGreater(len(changed), 100)
            # Bars the height of a hole, in the top rebate, ending at the right margin.
            self.assertEqual(changed[:, 0].min(), l.barcode_y)
            self.assertEqual(changed[:, 0].max(), l.barcode_y+l.hole_h-1)
            self.assertLess(changed[:, 1].max()*2, w-l.text_x)
            self.assertGreater(changed[:, 1].max()*2, w-l.text_x-3*l.barcode_unit)
            self.assertGreater(changed[:, 1].min()*2, w-l.text_x-72*l.barcode_unit)
            if seed == 12:
                first = coded
        self.assertFalse(np.array_equal(first, coded), 'the bars follow the frame number')
        again, _, _, _ = film_border_host.draw(self.dll, ground, film_border_host.CONVERSION, barcode=12)
        np.testing.assert_array_equal(first, again)
        np.testing.assert_array_equal(bare, film_border_host.draw(self.dll, ground, film_border_host.CONVERSION, barcode=0)[0])
        # Dimmer than the text: bars blend with 80 % of its alpha.
        text, _, _, _ = film_border_host.draw(self.dll, ground, film_border_host.CONVERSION, 'MMMM')
        self.assertLess(int((first.view('<u4')[:l.hole_y, :, 0] & 255).max()), int((text.view('<u4')[:l.hole_y, :, 0] & 255).max()))

    def test_conversion_text_repeats_evenly_and_alternates(self):
        w, h = SMALL
        ground = film_border_host.pack(np.full((h, w, 3), 90, np.uint8))

        def starts(top, bottom=None):
            out, l, _, _ = film_border_host.draw(self.dll, ground, film_border_host.CONVERSION, top, bottom)
            band = np.any(out != ground, axis=2)[:l.hole_y].any(axis=0) if top else \
                np.any(out != ground, axis=2)[h-l.hole_y:].any(axis=0)
            edges = np.flatnonzero(np.diff(np.concatenate([[0], band.astype(np.int8)])) == 1)
            gaps = np.flatnonzero(np.diff(np.concatenate([[0], band.astype(np.int8)])) == -1)
            # Repeats are runs separated by the wide gap, not by letter spacing.
            groups = [edges[0]]
            for end, nxt in zip(gaps[:-1], edges[1:]):
                if (nxt-end)*2 >= l.text_gap//2:
                    groups.append(nxt)
            return np.array(groups)*2, out, l
        one, out, l = starts('12A '+film_border_host.ARROW)
        self.assertGreaterEqual(len(one), 4)
        self.assertLessEqual(np.ptp(np.diff(one)), 4, 'evenly spaced')
        self.assertGreaterEqual(one[0], l.text_x)
        self.assertLess(one[-1], w-l.text_x)
        both, out2, _ = starts('12A '+film_border_host.ARROW+film_border_host.ITEM+'MM '+film_border_host.ARROW)
        self.assertGreaterEqual(len(both), 3)
        # Alternating: the first and third repeats are the same glyphs, the second differs.
        luma = np.stack([out2[:l.hole_y, :, 0], out2[:l.hole_y, :, 1]], -1).reshape(l.hole_y, -1)
        window = lambda x: luma[:, max(x, 0):max(x, 0)+120]
        # (a repeat can start a pixel off the word grid)
        self.assertTrue(any(np.array_equal(window(both[0]), window(both[2]+shift)) for shift in (-1, 0, 1)))
        self.assertFalse(any(np.array_equal(window(both[0]), window(both[1]+shift)) for shift in (-1, 0, 1)))
        # Too long for the edge: cut at the margin.
        long_out, l, _, _ = film_border_host.draw(self.dll, ground, film_border_host.CONVERSION, None, 'M'*100)
        changed = np.argwhere(np.any(long_out != ground, axis=2)[h-l.hole_y:])
        self.assertLessEqual(changed[:, 1].max()*2, w-l.text_x)

    def test_conversion_print_stays_in_the_rebate_strip(self):
        w, h = SMALL
        p = picture(w, h)
        out, l, _, _ = film_border_host.draw(self.dll, p, film_border_host.CONVERSION, '12', 'CLASSIC CHROME')
        changed = np.any(out != p, axis=2)
        rows = np.flatnonzero(changed[:l.hole_y].any(axis=1))
        slack = l.smooth_h//20+2           # the bilinear edge of the glyphs
        self.assertGreaterEqual(rows.min(), l.text_top-slack)
        self.assertLessEqual(rows.max(), l.text_top+l.smooth_h+slack)

    def test_conversion_refuses_a_plane_with_no_room_for_holes(self):
        self.assertEqual(film_border_host.layout(self.dll, film_border_host.CONVERSION, 128, 128)[0], -22)

    def test_film_base_names(self):
        def base(name):
            out = ct.create_string_buffer(40)
            n = self.dll.FM_Border_film_base(name.encode(), out, 40)
            self.assertEqual(n, len(out.value))
            return out.value.decode()
        cases = {
            # the camera's own and film-sims' films
            'Provia': 'PROVIA', 'Velvia': 'VELVIA', 'Astia': 'ASTIA', 'Classic Chrome': 'CLASSIC CHROME',
            'Pro Neg. Hi': 'PRO NEG.', 'Pro Neg. Std': 'PRO NEG.', 'PRO Neg. Hi': 'PRO NEG.',
            'Monochrome STD': 'MONOCHROME', 'Monochrome Yellow': 'MONOCHROME', 'Monochrome Red': 'MONOCHROME',
            'Monochrome Green': 'MONOCHROME', 'MONOCHROME + Ye FILTER': 'MONOCHROME',
            'MONOCHROME + R FILTER': 'MONOCHROME', 'MONOCHROME + G FILTER': 'MONOCHROME',
            'Sepia': 'SEPIA', 'Eterna': 'ETERNA', 'Eterna Bleach Bypass': 'ETERNA',
            'Bleach Bypass (approx.)': 'BLEACH BYPASS', 'Classic Negative': 'CLASSIC NEGATIVE',
            'Nostalgic Negative': 'NOSTALGIC NEGATIVE',
            'Nostalgic Neg. (approx.)': 'NOSTALGIC NEGATIVE', 'Reala Ace': 'REALA ACE',
            'REALA ACE (approx.)': 'REALA ACE', 'Neutral': 'NEUTRAL',
            # as X-Processor 5 names its films (lib/still-passes/xp5/film.c)
            'CLASSIC Neg.': 'CLASSIC NEGATIVE', 'NOSTALGIC Neg.': 'NOSTALGIC NEGATIVE',
            'PRO Neg.': 'PRO NEG.', 'ETERNA BLEACH BYPASS': 'ETERNA',
            'PROVIA / STANDARD': 'PROVIA', 'Velvia / VIVID': 'VELVIA', 'ASTIA / SOFT': 'ASTIA',
            # card films: optional ACROS and Leica X, a custom film
            'ACROS (approx.)': 'ACROS', 'ACROS + Ye (approx.)': 'ACROS', 'ACROS + R (approx.)': 'ACROS',
            'ACROS + G (approx.)': 'ACROS', 'ACROS': 'ACROS', 'ACROS+Y': 'ACROS', 'ACROS+R': 'ACROS',
            'ACROS+G': 'ACROS', 'ACROS Y': 'ACROS', 'Acros Yellow': 'ACROS', 'LEICA X': 'LEICA X',
            'Desert 01': 'DESERT 01', 'Summer Street Y': 'SUMMER STREET', 'Eternal Sunshine': 'ETERNAL SUNSHINE',
            'Kodachrome-ish + Ye FILTER': 'KODACHROME-ISH', '': '', ' ': '',
        }
        for name, expected in cases.items():
            self.assertEqual(base(name), expected, name)
        # Truncates, always terminated.
        out = ct.create_string_buffer(8)
        self.assertEqual(self.dll.FM_Border_film_base(b'Classic Chrome', out, 8), 7)
        self.assertEqual(out.value, b'CLASSIC')

    def test_golden(self):
        w, h = SMALL
        p = picture(w, h)
        digests = {}
        for name, style in zip(film_border_host.STYLE_NAMES, range(5)):
            out, _, _, _ = film_border_host.draw(self.dll, p, style, 'FUJIFILM X70 '+film_border_host.ARROW+' 11',
                                     'CLASSIC CHROME '+film_border_host.ARROW+' 12A')
            digests[name] = hashlib.sha256(out.tobytes()).hexdigest()
        if not GOLDEN.exists():
            GOLDEN.write_text(json.dumps(digests, indent=2)+'\n')
        self.assertEqual(digests, json.loads(GOLDEN.read_text()))


if __name__ == '__main__':
    unittest.main()
