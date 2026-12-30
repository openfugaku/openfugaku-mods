"""REALA ACE's selective-color group is carried by lib/color-chrome's REALA ACE bank at OFF / OFF, which must be
this firmware's group (generate.after_stage)."""
import copy
import unittest

from decomp.mods.lib.films import generate


def group():
    """The group as x100vi_inputs records it, from lib/color-chrome's bank (the same extractor)."""
    chrome = generate.firmware_tables()
    bank = chrome['reala_ace']['00']
    return dict(enabled=1, header_selector=3, header=bank['header'], boundaries=chrome['boundaries'], tint_gains=[512, 512],
                rows=[dict(codes=r[:3], primary=r[3:7], secondary=r[7:]) for r in bank['rows']])


class SelectiveColor(unittest.TestCase):
    def test_reala_ace_group_runs_after_the_stage_and_other_films_have_none(self):
        self.assertIn('reala_selective_color', generate.after_stage(dict(reala_selective_color=group())))
        self.assertEqual(generate.after_stage({}), {})

    def test_a_group_unlike_the_color_chrome_bank_is_refused(self):
        for change in (lambda g: g['rows'][4]['primary'].__setitem__(1, -172), lambda g: g['boundaries'].reverse(),
                       lambda g: g.__setitem__('enabled', 0)):
            g = copy.deepcopy(group())
            change(g)
            with self.assertRaises(ValueError):
                generate.after_stage(dict(reala_selective_color=g))


if __name__ == '__main__':
    unittest.main()
