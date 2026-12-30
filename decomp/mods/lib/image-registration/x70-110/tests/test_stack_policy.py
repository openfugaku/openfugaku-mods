"""Stack admission gates, independent of feature detection and affine fitting."""
import ctypes as c
import unittest

from tools.pro_stack_admission import Fit, Policy, Quality, load_stack_policy


def point(x, y):
    return (round(x * 8) << 16) | round(y * 8)


class StackPolicyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.library = load_stack_policy(sanitize=True)

    def setUp(self):
        self.coordinates = [(96 + x * 32, 64 + y * 22) for y in range(16) for x in range(16)]
        self.reference = (c.c_uint * 256)(*[point(x, y) for x, y in self.coordinates])
        self.frame = (c.c_uint * 256)(*self.reference)
        self.fit = Fit(0, 1, (c.c_int * 6)(65536, 0, 0, 65536, 0, 0))
        self.policy = Policy(32, 16, 85, 6, 50, 32)
        self.quality = Quality()

    def validate(self):
        return self.library.x70_registration_stack_validate(
            self.reference, self.frame, 256, 640, 480, self.fit, self.policy, self.quality)

    def test_identity_and_fractional_translation_have_distributed_support(self):
        for dx, dy in ((0, 0), (8.5, -6.25), (-18.125, 12.5)):
            self.frame[:] = [point(x + dx, y + dy) for x, y in self.coordinates]
            self.fit.matrix[4], self.fit.matrix[5] = round(dx * 65536), round(dy * 65536)
            self.assertEqual(self.validate(), 0)
            self.assertEqual((self.quality.pairs, self.quality.inliers), (256, 256))
            self.assertEqual((self.quality.cells, self.quality.quadrants), (9, 15))

    def test_coherent_points_on_one_subject_cannot_admit_a_whole_image(self):
        self.reference[:] = [point(210 + x % 16, 180 + x // 16) for x in range(256)]
        self.frame[:] = self.reference
        self.assertEqual(self.validate(), -61)
        self.assertEqual(self.quality.inliers, 256)
        self.assertLess(self.quality.cells, 6)

    def test_invalid_and_incorrect_pairs_do_not_inflate_coverage(self):
        order = [(index * 37) % 256 for index in range(88)]
        for index in order[:48]:
            self.reference[index] = self.frame[index] = 0xffffffff
        for index in order[48:]:
            x, y = self.coordinates[index]
            self.frame[index] = point(x + 8, y)
        self.assertEqual(self.validate(), -61)
        self.assertEqual((self.quality.pairs, self.quality.inliers), (208, 168))
        self.policy.minimum_inlier_percent = 80
        self.assertEqual(self.validate(), 0)

    def test_euclidean_residual_gate_uses_q3_precision(self):
        self.frame[:] = [point(x + 1.5, y + 1.5) for x, y in self.coordinates]
        self.assertEqual(self.validate(), -61)
        self.assertEqual(self.quality.inliers, 0)
        self.policy.residual_q3 = 18
        self.assertEqual(self.validate(), 0)

    def test_source_support_rejects_an_otherwise_perfect_fit(self):
        self.frame[:] = [point(x + 40, y) for x, y in self.coordinates]
        self.fit.matrix[4] = 40 * 65536
        self.assertEqual(self.validate(), -61)
        self.assertEqual(self.quality.inliers, 256)

    def test_original_solver_rejection_and_malformed_matrices_cannot_pass(self):
        self.fit.stock_status = 0
        self.assertEqual(self.validate(), -61)
        self.fit.stock_status = 1
        for matrix in ((-65536, 0, 0, 65536, 0, 0),
                       (2147483647, -2147483648, -2147483648, 2147483647, 0, 0),
                       (65536, 0, 0, 65536, -2147483648, 2147483647)):
            self.fit.matrix[:] = matrix
            self.assertEqual(self.validate(), -61)

    def test_bad_points_and_bad_policy_refuse(self):
        self.frame[0] = point(641, 10)
        self.assertEqual(self.validate(), -22)
        self.frame[:] = self.reference
        self.policy.border = 400
        self.assertEqual(self.validate(), -22)


if __name__ == '__main__':
    unittest.main()
