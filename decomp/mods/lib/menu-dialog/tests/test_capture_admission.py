"""Budget exits must not promote stale copies or frames with missing ink."""
import unittest
from decomp.mods.lib.menu_dialog.tests.capture_admission import PublicationPair

class CaptureAdmissionTests(unittest.TestCase):
    def test_budget_exit_after_invalid_frame_rejects_historical_equal_copies(self):
        pair = PublicationPair()
        # A valid old copy, an unfinished redraw, another equal old copy,
        # then a blank/invalid final sample at the instruction-budget exit.
        historical = []
        accepted = False
        for digest in ('old-copy', None, 'old-copy', None):
            if digest is not None: historical.append(digest)
            accepted = pair.observe(digest)
        self.assertEqual(historical[-2:], ['old-copy', 'old-copy'])
        self.assertFalse(accepted)

    def test_only_consecutive_qualified_equal_samples_accept(self):
        pair = PublicationPair()
        for digest in ('old', 'new', None, 'new'):
            self.assertFalse(pair.observe(digest))
        self.assertTrue(pair.observe('new'))

if __name__ == '__main__': unittest.main()
