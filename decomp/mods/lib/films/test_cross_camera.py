"""Tests for cross_camera.py: the X100VI -> X70 film mapping."""
import unittest

from decomp.mods.lib.films import cross_camera

PROVIA = dict(matrix=[1332, -399, 91, -27, 1126, -75, 73, -308, 1259], chroma=[1295, -6, 218, 1565])
CHROME = dict(matrix=[1379, -272, -83, 17, 1025, -18, 87, -293, 1230], chroma=[1032, 5, 88, 1079])


class Mapping(unittest.TestCase):
    def test_identical_cameras_map_to_identity(self):
        m = cross_camera.Mapping([(PROVIA, PROVIA), (CHROME, CHROME)])
        self.assertEqual(m.matrix(PROVIA['matrix']), PROVIA['matrix'])
        self.assertEqual(m.chroma([887, 49, 101, 893]), [887, 49, 101, 893])

    def test_mapping_reproduces_x70_films_and_keeps_row_sums(self):
        identity = dict(matrix=[1024, 0, 0, 0, 1024, 0, 0, 0, 1024], chroma=[1024, 0, 0, 1024])
        m = cross_camera.Mapping([(PROVIA, identity)])
        self.assertEqual(m.matrix(identity['matrix']), PROVIA['matrix'])
        self.assertEqual(m.chroma([1024, 0, 0, 1024]), [1295, 0, 0, 1565])
        # A source whose rows do not sum to 1024 (Nostalgic Neg.'s warm cast)
        # keeps the rounded row sums of K @ M.
        source = [1219, 40, -153, -116, 1101, 56, -47, -267, 1338]
        sums = [sum(m.k[i][k] * source[3 * k + j] for k in range(3) for j in range(3)) for i in range(3)]
        warm = m.matrix(source)
        self.assertEqual([sum(warm[i:i + 3]) for i in (0, 3, 6)], [round(v) for v in sums])
        self.assertNotEqual([round(v) for v in sums], [1024] * 3)


    def test_chroma_correction_scales_cr_and_cb_rows_separately(self):
        m = cross_camera.Mapping([(PROVIA, PROVIA)], chroma_correction=(0.5, 0.25))
        self.assertEqual(m.chroma([1000, 10, 20, 1000]), [500, 5, 5, 250])


class PortedMatrix(unittest.TestCase):
    def test_monochrome_films_keep_the_x100vi_matrix_unmapped_and_color_films_are_mapped(self):
        from decomp.mods.lib.films.generate import ported_matrix
        identity = dict(matrix=[1024, 0, 0, 0, 1024, 0, 0, 0, 1024], chroma=[1024, 0, 0, 1024])
        m = cross_camera.Mapping([(PROVIA, identity)])
        red = [1492, -329, -139, 503, 1097, -576, 151, -380, 1253]
        film = lambda enum: dict(enum=enum, colour_matrix=dict(coefficients=dict(q10=red)))
        for acros in (14, 15, 16, 17):
            self.assertEqual(ported_matrix(m, film(acros)), red)
        self.assertNotEqual(ported_matrix(m, film(18)), red)

if __name__ == '__main__':
    unittest.main()
