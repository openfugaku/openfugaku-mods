"""Shutter walkthrough items are unique and each discovers one guide."""
import ast
import unittest
from pathlib import Path
from unittest.mock import Mock, patch
from types import SimpleNamespace

from fujimod.walkthroughs import discover

HERE = Path(__file__).resolve().parent


def _items():
    tree = ast.parse((HERE / 'shutter.py').read_text())
    for node in tree.body:
        if isinstance(node, ast.Assign) and getattr(node.targets[0], 'id', '') == 'ITEMS':
            return ast.literal_eval(node.value)
    raise AssertionError('shutter.py defines no ITEMS')


class ShutterWalkthroughTests(unittest.TestCase):
    def test_items_are_unique(self):
        items = _items()
        self.assertEqual(len(items), len(set(items)))

    def test_first_page_key_checks_use_a_named_card(self):
        from tools.walkthroughs.target import selected
        with selected('x70-110'):
            from decomp.mods.lib.menu.walkthroughs.deep_page_keys import FIRST_PAGE
        self.assertIn(FIRST_PAGE, _items())

    def test_binding_rows_include_only_visible_editor_entries(self):
        items = _items()
        self.assertNotIn('bindings_press_row', items)
        self.assertNotIn('bindings_value_row', items)
        self.assertIn('bindings_action_row', items)
        for notch in range(19):
            self.assertIn(f'bindings_position_{notch}', items)

    def test_each_item_discovers_one_test_walkthrough(self):
        found = discover(HERE / 'shutter.py')
        self.assertEqual(len(found), len(_items()))
        self.assertEqual({item.role for item in found}, {'test'})
        self.assertEqual(len({item.title for item in found}), len(found))

    def test_compiled_menu_selects_its_own_controls_and_retains_present_items(self):
        from tools.walkthroughs.target import selected
        names={'shape_surround_item','bindings_position_0','bindings_row_rear_command_dial'}
        with selected('xe2-411',menu_items=names):
            found=discover(HERE / 'shutter.py')
        self.assertEqual({item.name for item in found},{'half_press_'+name for name in names})

    def test_recipe_return_guides_require_the_recipe_pages_to_be_compiled(self):
        from tools.walkthroughs.target import selected
        recipe_names = {'recipes_list', 'recipe_actions', 'recipe_actions_held',
                        'save_current_confirmation'}
        for names in (set(), {'recipes_edit_save'}):
            with selected('xe2-411', menu_items=names):
                found = {item.name for item in discover(HERE / 'halfpress_return.py')}
            with self.subTest(compiled=names):
                self.assertEqual(found & recipe_names, recipe_names if names else set())
                self.assertIn('shooting_list', found)

    def test_assignment_binds_the_first_linked_action(self):
        from decomp.mods.lib.menu.walkthroughs import shutter
        items={200:dict(label_text='SURROUND VIEW'),0:dict(label_text='FACE DETECTION')}
        guide=object()
        for mods,index,label in (([200,250,300],28,'SURROUND VIEW'),([],1,'FACE DETECTION')):
            camera=SimpleNamespace(symbols=dict(bindings_action_row=100),
                inventory=SimpleNamespace(binding_choices={100:dict(native_owners=list(range(27)),
                    mod_owners=mods)},items=items),open_menu_item=Mock())
            with self.subTest(mods=mods), patch.object(shutter,'choose_row') as choose:
                shutter._mod_action('bindings_row_exposure_compensation_dial')(camera,guide)
                choose.assert_called_once_with(camera,guide,'bindings_action_row',index,f'Choose {label}')

    def test_position_checks_use_the_control_with_all_enrolled_rows(self):
        from decomp.mods.lib.menu.walkthroughs import shutter
        controls = [dict(id='exposure_compensation_dial', kind='position', notches=list(range(13))),
                    dict(id='shutter_speed_dial', kind='position', notches=list(range(15)))]
        stock = SimpleNamespace(profile=dict(binding_controls=[row['id'] for row in controls]),
                                controls=lambda: dict(controls=controls))
        camera=SimpleNamespace(symbols=dict(bindings_action_row=100,shape_surround_item=300),
            inventory=SimpleNamespace(manifest=dict(target='xe2-411'),
                binding_choices={100:dict(native_owners=[],mod_owners=[300])},
                items={300:dict(label_text='SURROUND VIEW')}),open_menu_item=Mock())
        with patch.object(shutter, 'StockInputs', return_value=stock), \
                patch.object(shutter, 'choose_row'):
            shutter._setup('bindings_position_14')(camera, object())
        self.assertEqual(camera.open_menu_item.call_args_list[0].args, ('bindings_row_shutter_speed_dial',))


if __name__ == '__main__':
    unittest.main()
