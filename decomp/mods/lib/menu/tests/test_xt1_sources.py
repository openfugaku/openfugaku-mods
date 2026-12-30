"""The X-T1 menu backend is the shared source list without the report queries."""
import json
from pathlib import Path
import unittest

from decomp.tools import mod
from tools import firmware_registry as registry
from tools.bringup.locators import menu_layout
from tools.bringup.locators.corpus import Corpus
from tools import stock_facts

MENU = Path(__file__).resolve().parents[1]
QUERIES = 'arch/arm32/range.c'


class Xt1MenuSources(unittest.TestCase):
    def setUp(self):
        self.shared = json.loads((MENU / 'lib.json').read_text())
        wiring = json.loads((mod.MODS / 'targets/wiring/xt1-552.json').read_text())
        self.xt1 = wiring['sources']['menu']

    def test_only_the_report_queries_are_omitted(self):
        # A source added to lib/menu must be added to the X-T1 wiring too.
        self.assertIn(QUERIES, self.shared['sources'])
        self.assertEqual(self.xt1, [name for name in self.shared['sources'] if name != QUERIES])
        # The wiring replaces target_sources as well, so the X-T1 must have none to lose.
        self.assertNotIn('xt1-552', self.shared.get('target_sources', {}))

    def test_the_frontends_that_need_them_cannot_build(self):
        """The option picker hooks stock routines the X-T1 has not resolved, and
        the Fn frontend needs a scene it does not have. Restore range.c's queries
        for the X-T1 before either can build there."""
        entry = registry.load('xt1-552')
        symbols = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts']['mod_symbols']['value']['symbols']
        picker = (MENU / 'picker.c').read_text()
        for name in ('ov48_draw_status_panel_01b04024', 'ov48_menu_step_selectable_entry'):
            self.assertIn(name, picker)
            self.assertNotIn(name, symbols)
        self.assertNotIn('UILIB_SUB_SCR_CUSTOMMENU',
                         menu_layout.enum_names(Corpus('xt1-552'), 'UILIB_SUB_SCR_SETUP'))


if __name__ == '__main__':
    unittest.main()
