"""X100VI numbers for the stock level names (lib/resources x70_level_labels.h).

The X100VI manual lists COLOR, SHARPNESS and HIGH ISO NR as -4 .. +4 and
HIGHLIGHTS/SHADOWS as -2 .. +4, all numbers, so the X70's word names
("(+2) HIGH", "( 0) MID", "(-1) MEDIUM LOW") become numbers wherever one
table labels them."""
from pathlib import Path
import re
import unittest

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs  # noqa: E402

HEADER = ROOT/'decomp/mods/lib/resources/include/x70_level_labels.h'
WHOLE = ['+4', '+3', '+2', '+1', '0', '-1', '-2', '-3', '-4']
HALVES = ['+1.5', '+0.5', '-0.5', '-1.5', '+2.5', '+3.5']
# Setting name, SHOOTING MENU node keys in row order, whose level is 2 - row.
SETTINGS = {'UI_SETP_STILLCOLOR': [0, 1, 2, 3, 4], 'UI_SETP_SHARPNESS': [0, 1, 2, 3, 4],
            'UI_SETP_HIGHLIGHT': [0, 1, 2, 3, 4], 'UI_SETP_SHADOW': [0, 1, 2, 3, 4],
            'UI_SETP_NR': [4, 3, 2, 1, 0]}


def table(name):
    body = re.search(name + r'\[\d+\][^=]*=\s*\{(.*?)\};', HEADER.read_text(), re.S).group(1)
    return re.findall(r'X70_LABEL\("([^"]*)"\)', body)


class LevelLabels(unittest.TestCase):
    def test_whole_steps_are_the_x100vi_numbers(self):
        self.assertEqual(table('x70_level_labels'), WHOLE)

    def test_half_steps_are_the_x100vi_numbers(self):
        self.assertEqual(table('x70_half_labels'), HALVES)

    def test_labels_fit_the_narrowest_popup_and_tile(self):
        # Stock's narrowest labels are three glyphs wide ("(0)"); a number is
        # never longer than a signed half step.
        for text in WHOLE + HALVES:
            self.assertRegex(text, r'^(0|[+-]\d(\.5)?)$')
            self.assertLessEqual(len(text), 4)

    def test_no_word_in_the_table(self):
        for text in table('x70_level_labels') + table('x70_half_labels'):
            self.assertFalse(re.search(r'[A-Za-z()]', text), text)

    def test_index_macros(self):
        header = HEADER.read_text()
        self.assertIn('x70_level_labels[4 - (level)]', header)
        self.assertIn('x70_half_labels[n]', header)

    def test_stock_rows_run_plus2_to_minus2(self):
        """Row i of each SHOOTING MENU node is level 2 - i, which the label
        assignment relies on."""
        firmware = StockInputs('x70-110')
        by_name = {v: k for k, v in firmware.setting_names.items()}
        nodes = {}
        for pointer, node in firmware.graph.nodes.items():
            if node['code'] == 1 and node['kind'] == 0 and node['rows']:
                nodes.setdefault(node['setting'], []).append(node)
        for name, keys in SETTINGS.items():
            found = nodes.get(by_name[name], [])
            self.assertEqual(len(found), 1, name)
            self.assertEqual([r['key'] for r in found[0]['rows']], keys, name)

    def test_every_owner_uses_the_table(self):
        mods = ROOT/'decomp/mods'
        extensions = (mods/'tone-steps/extensions.c').read_text()
        self.assertIn('word[1]=X70_LEVEL_LABEL(2-index)', extensions)
        self.assertIn('X70_LEVEL_LABEL(2-(int)i)', extensions)
        self.assertIn('X70_HALF_LABEL(n<4?n:n==4?4:5)', extensions)
        nr = (mods/'lib/menu-stock-choices/noise/exr2/rows.c').read_text()
        self.assertIn(': X70_LEVEL_LABEL(2 - (int)i)', nr)


if __name__ == '__main__':
    unittest.main()
