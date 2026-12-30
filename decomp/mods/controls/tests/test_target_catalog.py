"""Target catalog emission; synthetic contracts are not firmware qualification."""
import importlib.util
from pathlib import Path
from types import SimpleNamespace
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[4]
HERE = ROOT / 'decomp/mods/lib/bindings'
spec = importlib.util.spec_from_file_location('target_bindings_catalog', HERE / 'gen_catalog.py')
catalog = importlib.util.module_from_spec(spec)
spec.loader.exec_module(catalog)


class TargetCatalogTests(unittest.TestCase):
    def test_body_without_a_ring_emits_only_its_declared_controls(self):
        # Deliberately no ring setting, menu node, native_node or ROM reader.
        # A ringless target must never request any of them.
        controls = [dict(id='ae_lock_button', kind='button', bindable=True, key=36),
                    dict(id='af_lock_button', kind='button', bindable=True, key=48),
                    dict(id='command_control', kind='turning', bindable=True,
                         decrease=dict(key=43), increase=dict(key=44))]
        setting_names = {1: 'UI_SETP_ISO', 2: 'UI_SETP_DRANGE', 3: 'UI_SETP_NR', 4: 'UI_SETP_WB',
                         653: 'UI_SETP_SHUTTER_STEP', 646: 'UI_SETP_FNUMBER'}
        firmware = SimpleNamespace(inputs={}, target={}, profile=dict(binding_controls=[c['id'] for c in controls]),
            setting_names=setting_names, controls=lambda: dict(controls=controls), json=None)
        # The body's public controls, in the order the input service numbers them.
        physical = dict(controls=dict(af_lock_button={}, command_control={}))
        actions = [
            dict(id='iso', label='ISO', setting_name=setting_names[1], ordering='CYCLIC',
                 values=[dict(name='0', number=None), dict(name='1', number=None)]),
            dict(id='drange', label='DYNAMIC RANGE', setting_name=setting_names[2], ordering='CYCLIC',
                 values=[dict(name='0', number=65535), dict(name='1', number=100)]),
            dict(id='nr', label='NOISE REDUCTION', setting_name=setting_names[3], ordering='DIRECTIONAL',
                 values=[dict(name='3', number=4096), dict(name='2', number=8192), dict(name='1', number=12288)]),
            dict(id='white_balance', label='WHITE BALANCE', setting_name=setting_names[4], ordering='CYCLIC',
                 values=[dict(name='0', number=2), dict(name='1', number=32776)]),
        ]
        from decomp.mods.lib.resources import stock_choices
        from decomp.mods.lib.menu_buttons import menu_buttons
        from tools.bringup import control_mod
        with tempfile.TemporaryDirectory() as directory, \
                patch.object(stock_choices, 'inputs', return_value=firmware), \
                patch.object(catalog, 'stock_actions', return_value=actions), \
                patch.object(menu_buttons, 'contract', return_value=dict(FIRST_KEY=9, CAPACITY=32)), \
                patch.object(control_mod, 'documents', return_value=(physical, {})):
            catalog.generate(Path(directory), 'synthetic-ringless')
            header = (Path(directory) / 'bindings_catalog.h').read_text()
            source = (Path(directory) / 'bindings_catalog.c').read_text()
        self.assertIn('#define FUJIMOD_HAS_CONTROL_RING 0', header)
        self.assertIn('#define FUJIMOD_SHUTTER_STEP_SETTING 0x28d', header)
        self.assertIn('#define FUJIMOD_APERTURE_SETTING 0x286', header)
        self.assertIn('{"iso", FUJIMOD_BINDING_ISO}', source)
        self.assertIn('fujimod_control_input[FUJIMOD_CONTROL_COUNT] = {255, 0, 1};', source)
        self.assertIn('#define FUJIMOD_BINDING_MENU_FIRST_KEY 9', header)
        self.assertIn('#define FUJIMOD_BINDING_MENU_ROWS(X) '
                      'X(ae_lock_button, AE_LOCK_BUTTON, 1, "AE-L BUTTON", BUTTON) '
                      'X(af_lock_button, AF_LOCK_BUTTON, 2, "AF-L BUTTON", BUTTON) '
                      'X(command_control, COMMAND_CONTROL, 3, "COMMAND CONTROL", TURNING)\n', header)
        self.assertNotIn('FUJIMOD_CONTROL_CONTROL_RING', header)
        self.assertNotIn('FUJIMOD_RING_', header)
        self.assertNotIn('fujimod_ring_', source)
        self.assertNotIn('keys_auto_lever', source)

    def test_missing_control_label_and_capacity_remain_errors(self):
        from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
        with self.assertRaisesRegex(StockInputError, 'label unavailable'):
            catalog.binding_menu_rows([dict(id='unreviewed_control')], 32)
        with self.assertRaisesRegex(StockInputError, 'append capacity'):
            catalog.binding_menu_rows([dict(id='ae_lock_button'), dict(id='af_lock_button')], 2)


if __name__ == '__main__':
    unittest.main()
