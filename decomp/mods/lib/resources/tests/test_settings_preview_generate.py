"""The preview context header from each body's located menu facts."""
import importlib.util
import json
from pathlib import Path
import unittest

from tools import firmware_registry as registry
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
from tools import stock_facts

SPEC = importlib.util.spec_from_file_location('settings_preview_generate',
                                              Path(__file__).resolve().parents[1] / 'settings/generate_preview.py')
generate = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(generate)


def facts(firmware_id):
    return json.loads(stock_facts.firmware_file(registry.load(firmware_id), 'facts.json').read_text())['facts']


class PreviewFactsTests(unittest.TestCase):
    def test_x70_has_its_cursor_node_and_q_root(self):
        text = generate.cursor_header('x70-110', facts('x70-110'))
        for line in ('CURSOR_NODE_OFFSET 0x0u', 'CURSOR_START_OFFSET 0x8u', 'CURSOR_ACTIVE_OFFSET 0x1368u',
                     'NODE_KIND_OFFSET 0x0u', 'NODE_SETTING_OFFSET 0x8u', 'NODE_CHILDREN_OFFSET 0x18u',
                     'QUICK_KIND 0xadu'):
            self.assertIn('#define FM_SETTINGS_PREVIEW_' + line, text)

    def test_x20_q_context_is_its_proved_q_root(self):
        text = generate.header('x20-103', facts('x20-103'))
        for line in ('CURSOR_ACTIVE_OFFSET 0x400u', 'NODE_SETTING_OFFSET 0x8u', 'NODE_CHILDREN_OFFSET 0x20u',
                     'QUICK_KIND 0x7bu'):
            self.assertIn('#define FM_SETTINGS_PREVIEW_' + line, text)

    def test_an_entry_form_body_keeps_its_own_preview(self):
        text = generate.header('x70-110', facts('x70-110'))
        self.assertNotIn('FM_SETTINGS_PREVIEW_CURSOR', text)

    def test_an_unreviewed_cursor_refuses_with_its_name(self):
        document = facts('x20-103')
        document['mod_layouts']['value']['fields']['MENU_CURSOR_CLASSIFIER']['status'] = 'incomplete'
        with self.assertRaisesRegex(StockInputError, 'MENU_CURSOR_CLASSIFIER'):
            generate.header('x20-103', document)


if __name__ == '__main__':
    unittest.main()
