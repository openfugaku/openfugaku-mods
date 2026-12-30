"""Only legacy records with enrollment data admit actions outside compiler catalog."""
import unittest

from decomp.mods.lib.settings.generate import action_identifiers


class ActionDeclarationTests(unittest.TestCase):
    def test_vocabulary_only_records_do_not_admit_actions(self):
        declarations = """\
/* Existing enrollment form. */
ACTION(SURROUND_VIEW, binding, item, label, records, 5, X70_QFN_ASSIGN_BOTH)
ACTION(RAW_VIEW)
"""
        self.assertEqual(action_identifiers(declarations), ['SURROUND_VIEW'])


if __name__ == '__main__':
    unittest.main()
