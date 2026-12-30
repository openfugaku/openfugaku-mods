"""Host-only reference invariants; ARM equality is in qualify_settings.py."""
import unittest

import numpy as np

from decomp.mods.lib.halation.tests import oracle


class ReferenceTests(unittest.TestCase):
    def test_existing_looks_keep_every_parameter(self):
        for color, old_gains in enumerate(((96, 160, 256), (48, 80, 128))):
            for strength, gain in enumerate(old_gains, 2):
                self.assertEqual(oracle.setting(strength, color, oracle.LARGE, 4896),
                                 oracle.Config(gain=gain, tint=(1, 0)[color], spread=256))
            self.assertAlmostEqual(oracle.GAINS[color][1]/old_gains[0], 0.6, delta=0.005)

    def test_red_adds_the_same_light_and_redder_chroma(self):
        warm, red = (oracle.setting(4, c, oracle.LARGE, 720) for c in (0, 2))
        t = oracle.tables(warm)
        wa, wt = oracle.derived(t['linear'], warm)
        ra, rt = oracle.derived(t['linear'], red)
        self.assertTrue(np.array_equal(wa, ra))
        self.assertTrue((rt[:, 1]-rt[:, 0] > wt[:, 1]-wt[:, 0]).all())
        _, nt = oracle.derived(t['linear'], oracle.setting(4, 1, oracle.LARGE, 720))
        self.assertFalse(nt.any())


if __name__ == '__main__':
    unittest.main()
