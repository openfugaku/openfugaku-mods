"""lib/films/toe: the lookup builder against its Python reference, and against the X100VI gray ramp."""
import ctypes
from pathlib import Path
import unittest

import numpy as np

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
ROOT = HERE.parents[5]
from decomp.mods.lib.films import generate  # noqa: E402
from decomp.mods.lib.films.toe.tests import toe_reference as ref  # noqa: E402
from tools.ctest.ninja import HostBuilder, HostLink, HostObject  # noqa: E402

RNG = np.random.default_rng(7)
U16, U8 = ctypes.POINTER(ctypes.c_uint16), ctypes.POINTER(ctypes.c_uint8)


class Stage(ctypes.Structure):
    _fields_ = [('gain', U16), ('segments', U8), ('points', U16), ('film_segments', U8), ('film_points', U16),
                ('row', U16)]


class Table(ctypes.Structure):
    _fields_ = [('luma', ctypes.c_uint8*256), ('chroma', ctypes.c_uint16*256), ('first', ctypes.c_uint8),
                ('last', ctypes.c_uint8)]


def native():
    source = HostObject(LIB/'toe.c', flags=('-std=c99', '-O1', '-Wall', '-Wextra', '-Werror', '-fPIC'),
                        includes=(LIB/'include',), optional_warnings=False)
    return ctypes.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('film_toe', (source,)))))


def array(kind, values):
    return (kind*len(values))(*[int(v) for v in values])


def increasing(count, top):
    values = np.sort(RNG.integers(0, top, count))
    values[0], values[-1] = 0, top
    return values


class Reference(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.c = native()

    def lookup(self, gain, segments, points, film_segments, film_points, row):
        keep = [array(ctypes.c_uint16, gain), array(ctypes.c_uint8, segments), array(ctypes.c_uint16, points),
                array(ctypes.c_uint8, film_segments), array(ctypes.c_uint16, film_points), array(ctypes.c_uint16, row)]
        stage = Stage(*keep)
        table, work = Table(), (ctypes.c_uint32*256)()
        changed = self.c.film_toe_lookup(ctypes.byref(stage), ctypes.byref(table), work)
        self.assertEqual((table.first, table.last), ref.span(table.luma, table.chroma))
        return np.array(table.luma), np.array(table.chroma), bool(changed)

    def test_lookup_is_the_reference(self):
        """Random increasing curves, gain tables and rows (a curve that starts above 0 and one that ends below
        full scale among them): the C lookup is the reference's, value for value."""
        segments = [0, 0, 1, 2, 3, 4, 5, 6, 7]          # 16, 16, 32 ... 2048 inputs: 4096 in all
        for case in range(24):
            points, film_points = increasing(28, 16383), increasing(28, 16383)
            if case % 3 == 1:
                points[0] = film_points[0] = 700
                points.sort(), film_points.sort()
            if case % 3 == 2:
                points[-1] = 15000
                points.sort()
            if case % 4 == 0:
                film_points = points
            gain = RNG.integers(200, 0x1fff, 22)
            row = RNG.integers(200, 12000, 40) if case % 2 else np.resize(np.repeat(gain, 2), 40)
            want = ref.lookup(gain, segments, points, segments, film_points, row)
            got = self.lookup(gain, segments, points, segments, film_points, row)
            np.testing.assert_array_equal(got[0], want[0], f'luma, case {case}')
            np.testing.assert_array_equal(got[1], want[1], f'chroma, case {case}')
            self.assertEqual(got[2], want[2], case)

    def test_a_row_the_table_already_holds_is_the_identity(self):
        """A flat table and a flat row of the same gain: every luma maps to itself and the pass has no rows."""
        segments = [0, 0, 1, 2, 3, 4, 5, 6, 7]
        points = [round(16383*(i/27)**0.6) for i in range(28)]
        luma, chroma, changed = self.lookup([512]*22, segments, points, segments, points, [512]*40)
        np.testing.assert_array_equal(luma, np.arange(256))
        np.testing.assert_array_equal(chroma, np.full(256, 256))
        self.assertFalse(changed)

    def test_row_blends_the_anchors_per_control(self):
        anchors = RNG.integers(100, 16000, (4, 40))
        flat = array(ctypes.c_uint16, anchors.ravel())
        out = (ctypes.c_uint16*40)()
        for split in (0, 9, 15, 40):
            for h in range(-5, 10):
                for s in range(-5, 10):
                    self.c.film_toe_row(out, flat, h, s, split)
                    self.assertEqual(list(out), ref.row(anchors, h, s, split), (split, h, s))
        self.c.film_toe_row(out, flat, 0, 0, 9)
        self.assertEqual(list(out), list(anchors[1]))
        self.c.film_toe_row(out, flat, 8, -4, 9)
        self.assertEqual(list(out), list(anchors[0][:9]) + list(anchors[3][9:]))

    def test_pairs_are_the_reference(self):
        """Random pairs through a lookup that changes every luma, and through one that changes a band of them
        (pairs outside the band on one side are kept, a pair across it is not)."""
        for band in (None, (40, 90)):
            luma = np.sort(RNG.integers(0, 256, 256)).astype(np.uint8)
            chroma = RNG.integers(128, 513, 256).astype(np.uint16)
            if band:
                outside = (np.arange(256) < band[0]) | (np.arange(256) > band[1])
                luma[outside], chroma[outside] = np.arange(256)[outside], 256
                luma[band[0]], luma[band[1]] = band[0] + 1, band[1] - 1
            table = Table()
            table.luma[:], table.chroma[:] = luma.tolist(), chroma.tolist()
            table.first, table.last = ref.span(luma, chroma)
            words = RNG.integers(0, 256, (4096, 4), dtype=np.uint8)
            words[:64, 2:] = [[0, 255]]
            words[64:66] = [[30, 100, 0, 255], [100, 30, 255, 0]]     # across the band: the mean luma is in it
            buffer = words.copy().view('<u4').ravel()
            pointer = buffer.ctypes.data_as(ctypes.POINTER(ctypes.c_uint32))
            self.c.film_toe_pairs(pointer, ctypes.cast(ctypes.addressof(pointer.contents) + buffer.nbytes,
                                                      ctypes.POINTER(ctypes.c_uint32)), ctypes.byref(table))
            got, want = buffer.view(np.uint8).reshape(-1, 4), ref.pairs(words, luma, chroma)
            np.testing.assert_array_equal(got, want)
            if band:
                self.assertTrue((got[words[:, :2].max(1) < band[0]] == words[words[:, :2].max(1) < band[0]]).all())
                self.assertFalse((got[64:66, 2:] == words[64:66, 2:]).any())
            # A monochrome film's plane: gray pairs take two luma lookups, any other pair the full path.
            gray = words.copy()
            gray[::2, 2:] = 128
            buffer = gray.copy().view('<u4').ravel()
            pointer = buffer.ctypes.data_as(ctypes.POINTER(ctypes.c_uint32))
            self.c.film_toe_gray_pairs(pointer, ctypes.cast(ctypes.addressof(pointer.contents) + buffer.nbytes,
                                                           ctypes.POINTER(ctypes.c_uint32)), ctypes.byref(table))
            np.testing.assert_array_equal(buffer.view(np.uint8).reshape(-1, 4), ref.pairs(gray, luma, chroma))


class GrayRamp(unittest.TestCase):
    """Every ported row, DR slot and HIGHLIGHT / SHADOW step on the X-E2S 1.11: a gray of each 12-bit brightness
    through the stage as lib/films loads it and the lookup, against the X100VI's own curve input for it
    (e x row(e x)/512 through transfer's map), on this body's PROVIA curve."""

    @classmethod
    def setUpClass(cls):
        from tools.extract_x100vi_film_params import FILM_MAP
        from tools.extract_x100vi_film_engine import recover, x100vi_source
        image = x100vi_source()[0]
        engine = recover(image)
        indices = [FILM_MAP.get(e, 0) for e in generate.X100VI_ENUMS] + [generate.HS_STOCK_COLOR, generate.HS_STOCK_MONO]
        cls.toe = generate.hs_toe('xe2s-111', image, engine)
        cls.rows, film_rows, cls.ratio, _, _ = generate.hs_tables(image, indices, cls.toe)
        cls.ported = sorted({cls.rows[film_rows[i]] for i in range(len(generate.X100VI_ENUMS))})
        cls.carried, cls.strong, cls.split = generate.toe_rows(image, cls.ported, cls.toe)
        cls.by_band = staticmethod(generate.hs_records(image))
        film_fw, cfg = generate.stock_film_sources('xe2s-111')
        curve = generate.stock_curve(film_fw, generate.stock_recipe(film_fw, cfg, 0, 0)
                                     ['tone_curve_selectors'][0]['curve_a_by_dr_slot'][1])
        cls.segments, cls.points = curve['segment_log2'], curve['points']
        cls.curve = ref.curve(cls.segments, cls.points, np.arange(4096)).astype(float)

    def table(self, row, slot, h, s):
        """The 22 controls lib/films loads (film_hs_base, film_hs_scale) for half steps h, s."""
        step = lambda v, r, n: min(0x1fff, (v*(4096 + (r - 1024)*n) + 2048) >> 12)
        ratio, split = self.ratio[self.rows.index(row)][slot], [15, 12, 9, 6][slot]
        out = []
        for j, v in enumerate(self.toe['tables'][slot]):
            v, t = step(v, ratio[3][j], 4), (s if j < split else h)
            out.append(step(step(v, ratio[1][j], 4), ratio[2][j], t - 4) if t > 4 else
                       step(v, ratio[t > 0][j], abs(t)) if t else v)
        return out

    def x100vi(self, row, slot, h, s):
        """The X100VI's record at half steps h, s: its anchors blended per control (0x31388f8)."""
        anchors = np.array([self.by_band(row, generate.HS_ANCHOR_BANDS[tone], 0, slot) for tone in (-2, 0, 2, 4)], float)
        out = []
        for i in range(40):
            t = (s if i < self.split[slot] else h) + 4
            low = min(t//4, 2)
            out.append(anchors[low, i] + (anchors[low + 1, i] - anchors[low, i])*(t - 4*low)/4)
        return np.array(out)

    def errors(self, row, slot, h, s):
        """(mean, max) |luma - X100VI luma| over X100VI lumas 4..250, without and with the lookup."""
        toe, b = self.toe, np.arange(1, 4096)
        x = b/4095
        record = np.interp(np.minimum(toe['exposure']*b, 4095), np.arange(4096),
                           generate.bezier_basis(generate.HS_X100VI_WIDTHS) @ self.x100vi(row, slot, h, s))
        want = 4095*np.interp(np.minimum(toe['exposure']*x*record/512, 1), toe['x100vi_input'], toe['body_input'])
        truth = np.interp(want, np.arange(4096), self.curve)/64 - 0.5
        gain = self.table(row, slot, h, s)
        stage = ref.gray_luma(ref.curve(self.segments, self.points,
                                        np.minimum(b*ref.bezier(gain, ref.BODY_WIDTHS, b) >> 9, 4095)))
        n = self.ported.index(row)
        luma, _, _ = ref.lookup(gain, self.segments, self.points, self.segments, self.points,
                                ref.row(self.carried[n][slot], h, s, self.split[slot]))
        keep = (truth >= 4) & (truth < 250)
        shipped, folded = np.abs(stage - truth)[keep], np.abs(luma[stage] - truth)[keep]
        return (shipped.mean(), shipped.max()), (folded.mean(), folded.max())

    def test_every_state_is_at_the_plane_s_rounding(self):
        """With the lookup every state is near the 8-bit plane's rounding of the X100VI (0.25 of a code on average,
        0.5 at most, for a perfect lookup); without it single states miss by several codes."""
        shipped, folded = [], []
        for row in self.ported:
            for slot in range(1, 4):
                for h, s in [(t, t) for t in range(-4, 9, 2)] + [(-4, 8), (8, -4), (3, -1), (-3, 5)]:
                    without, with_lookup = self.errors(row, slot, h, s)
                    shipped.append(without + (row, slot, h, s))
                    folded.append(with_lookup + (row, slot, h, s))
        print(f'{len(folded)} states, mean / max codes from the X100VI: without the lookup '
              f'{np.mean([v[0] for v in shipped]):.2f} / {max(shipped, key=lambda v: v[1])[1:]}, with it '
              f'{np.mean([v[0] for v in folded]):.2f} / {max(folded, key=lambda v: v[1])[1:]}; '
              f'largest mean with it {max(folded)[:1] + max(folded)[2:]}')
        self.assertLess(np.mean([v[0] for v in folded]), 0.33)
        self.assertLess(max(v[0] for v in folded), 0.40)
        self.assertLess(max(v[1] for v in folded), 1.7)
        self.assertGreater(max(v[1] for v in shipped), 3.0)

    def test_rows_are_carried_for_the_ported_films_only(self):
        self.assertEqual(self.ported, [3, 4, 17, 22])
        self.assertEqual(self.split, [15*0 + s for s in self.split])
        self.assertEqual(np.shape(self.carried), (4, 4, 4, 40))
        self.assertEqual(np.shape(self.strong), (4, 40))
        self.assertLess(np.max(self.carried), 0x10000)
        self.assertEqual(generate.toe_rows(None, self.ported, None), ([], [], [0]*4))


if __name__ == '__main__':
    unittest.main()
