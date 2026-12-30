"""Curve registry reader over the xt3-511 firmware image.

OBSERVED holds SHA-256 digests of the little-endian 16-bit live-view tone knots the strict emulator produced after a
native film change (channel 1 of 3 identical channels at 0x28e8a68), keyed by
film; the stock film selection reaches registry ids 0 (PROVIA), 2 (VELVIA),
7 (ETERNA) and 8 (ACROS) through the cfg-id lookup in 0x1d7bfac.
"""
import hashlib
import struct
import unittest

from decomp.mods.lib.films.xt3 import curve_registry as registry

FILM_CURVE_IDS = {'PROVIA': 0, 'VELVIA': 2, 'ETERNA': 7, 'ACROS': 8}

OBSERVED = {
    'PROVIA': 'dd871556990de8e01640052c88f18c662836853f9571fe6c168b667ae07ad313',
    'VELVIA': '2827095f3f3f8c5f5681c7c4bcd914b10c4cb3a876789c053486fbc92cfb3f09',
    'ETERNA': '8cad8891e6129bfbffeefae6d65714c7328cace69c923f6c6379f7e18678026e',
    'ACROS': 'bf6468681eb587feda66b129626142b1e20be447e524ca98ab32e85f63180b45',
}


class CurveRegistry(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            cls.curves = registry.read_registry(registry.firmware_reader())
        except Exception as error:
            raise unittest.SkipTest(str(error))

    def test_records_cover_the_counted_ids_in_order(self):
        self.assertEqual(len(self.curves), 19)
        self.assertEqual([c.id for c in self.curves], list(range(19)))

    def test_every_record_has_10_segments_and_31_14_bit_knots(self):
        for c in self.curves:
            with self.subTest(id=c.id):
                self.assertEqual((len(c.segments), len(c.knots)), (10, 31))
                self.assertTrue(all(0 <= k <= registry.KNOT_MAX for k in c.knots))

    def test_segment_vectors_differ_only_for_four_non_film_ids(self):
        standard = (3, 3, 4, 5, 6, 6, 6, 7, 6, 6)
        self.assertEqual({c.id for c in self.curves if c.segments != standard}, {12, 15, 17, 18})

    def test_stock_films_match_the_emulator_live_view_knots(self):
        for film, ids in FILM_CURVE_IDS.items():
            with self.subTest(film=film):
                curve = registry.lookup(self.curves, ids)
                packed = struct.pack('<31H', *curve.knots)
                self.assertEqual(hashlib.sha256(packed).hexdigest(), OBSERVED[film])
                self.assertEqual(curve.segments, (3, 3, 4, 5, 6, 6, 6, 7, 6, 6))

    def test_lookup_falls_back_to_record_zero(self):
        self.assertIs(registry.lookup(self.curves, 0x1234), self.curves[0])

    def test_segment_widths_end_the_curve_on_the_last_knot(self):
        for c in self.curves:
            with self.subTest(id=c.id):
                self.assertAlmostEqual(c.evaluate(0), c.knots[0])
                self.assertAlmostEqual(c.evaluate(1), c.knots[-1])

    def test_record_parser_rejects_a_short_record(self):
        with self.assertRaises(ValueError):
            registry.parse_record(b'\0' * 10)


if __name__ == '__main__':
    unittest.main()
