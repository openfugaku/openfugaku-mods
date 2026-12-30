"""Custom settings v3 menu declarations: pages, rows and the root lease path."""
import json
import unittest

from decomp.mods.lib.tests import modtest


ROOT_ROWS = (
    'recipes_root_current_heading', 'recipes_root_current', 'recipes_root_save_new',
    'recipes_root_auto', 'recipes_root_unselect', 'recipes_root_favorites_heading',
    'recipes_root_c1', 'recipes_root_c2', 'recipes_root_c3', 'recipes_root_c4',
    'recipes_root_c5', 'recipes_root_c6', 'recipes_root_c7',
    'recipes_root_library_heading', 'recipes_root_mine', 'recipes_root_by_name', 'recipes_root_by_film',
    'recipes_root_by_author', 'recipes_root_any_color', 'recipes_root_any_mono', 'recipes_root_uses_custom',
    'recipes_root_hidden', 'recipes_root_erase_hidden', 'recipes_root_control', 'recipes_root_owner',
)
SETTING_ROWS = (
    'recipes_setting_author', 'recipes_setting_select', 'recipes_setting_move_a', 'recipes_setting_move_b',
    'recipes_setting_edit', 'recipes_setting_save_changes', 'recipes_setting_reset_changes',
    'recipes_setting_compare', 'recipes_setting_copy', 'recipes_setting_protect',
    'recipes_setting_erase', 'recipes_setting_rename',
)


class MenuV3Tests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.shared('x70-release')
        cls.manifest = modtest.load_manifest(cls.build)
        cls.items = {item['name'] for item in cls.manifest['menu_settings']['items']}
        cls.tree = json.loads((cls.build / cls.manifest['menu_manifest']['file']).read_text())['menu_tree']

    def test_root_page_has_the_v3_sections_and_rows(self):
        for name in ROOT_ROWS:
            self.assertIn(name, self.items)
        self.assertNotIn('recipes_films_page', self.items)
        children = self.manifest['menu_page_roots']['page_children']
        self.assertEqual(set(children['recipes_root']),
                         {'recipes_files_page', 'recipes_edit_page', 'recipes_setting_page', 'recipes_root_control',
                          'recipes_author_info_page'})
        # EDIT/CHECK, COMPARE WITH CURRENT and the destination share one page.
        self.assertEqual(set(children['recipes_setting_page']), {'recipes_edit_page'})

    def test_active_path_fits_the_four_native_roots(self):
        roots = self.manifest['menu_page_roots']
        self.assertEqual(roots['max_active_pages'], 4)
        self.assertEqual(len(roots['approved_roots']), 4)

    def test_focal_root_includes_setting_control_and_author_pages(self):
        nodes = self.tree['nodes']
        def children(parent):
            return sorted((node for node in nodes if node['parent'] == parent),
                          key=lambda node: node['order'])

        root = children('recipes')
        self.assertEqual([(node['name'], node['kind'], node['label_text']) for node in root[-2:]],
                         [('recipes.control', 'PAGE', 'SETTING CONTROL'),
                          ('recipes.owner', 'PAGE', 'ENTER AUTHOR INFO')])
        control_ids = ('grain_effect', 'color_chrome', 'halation', 'clarity', 'smooth_skin', 'light_leaks',
                       'd_range_priority', 'film_borders', 'negative', 'date_stamp', 'matte')
        controls = children('recipes.control')
        self.assertEqual([(node['kind'], node['action']) for node in controls],
                         [('VALUE', f'recipes_control_{name}') for name in control_ids])
        self.assertEqual([(node['kind'], node['action'], node['label_text'])
                          for node in children('recipes.owner')],
                         [('COMMAND', 'recipes_author_name', 'NAME'),
                          ('COMMAND', 'recipes_author_url', 'URL')])

    def test_setting_and_value_pages_are_declared(self):
        for name in SETTING_ROWS:
            self.assertIn(name, self.items)
        # One pool of rows for EDIT/CHECK, COMPARE WITH CURRENT and the destination.
        for index in range(20):
            self.assertIn(f'recipes_edit_row_{index}', self.items)
        for name in ('recipes_save_all', 'recipes_compare_page', 'recipes_picker_page'):
            self.assertNotIn(name, self.items)
        for index in range(16):
            self.assertIn(f'recipes_list_row_{index}', self.items)

    def test_qfn_has_eight_choices(self):
        recall = next(item for item in self.manifest['menu_settings']['items']
                      if item['name'] == 'recipes_recall')
        # The runtime table holds the hidden blank record and its terminator;
        # the declaration reserves eight logical C1-C7/NONE choices.
        self.assertGreaterEqual(recall['capacity'], 8)
