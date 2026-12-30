"""X-T20 enrollment with saved menu preferences and the release feature selection."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built, needs_linked
from tools.walkthroughs.fixtures import SETTINGS, card_files, settings_loaded


@needs_built('color-chrome', 'desqueeze', 'eye-sensor-delay', 'film-editor',
             'menu-animations', 'recipe-qr-export', 'recipes')
@needs_linked('FM_XppFocal_menuState', 'xpp_menu_status', 'menu_theme_settings')
@card_files({SETTINGS: json.dumps({
    'menu': {'style': 'stock'},
    'films': {'hidden': [5, 7, 8, 9, 10]},
    'xpp_assignments': {'q5': 'ASPECT RATIO', 'q9': 'OUTSIDE FRAME DISPLAY'},
    'controls': {'dial': {'version': 3, 'exposure_compensation_dial': {'action': 'iso'}}},
    'recipes': {'current': 'FIRST.JSN', 'c1': 'FIRST.JSN',
                'c2': 'SECOND.JSN', 'c3': 'THIRD.JSN'},
    'mods': {'hidden': []},
}).encode('ascii')})
@walkthrough('Enroll the X-T20 release menu rows with saved preferences', role='test')
def release_menu_rows(camera, guide):
    settings_loaded(camera, 'menu_theme_settings')
    assert camera.word('menu_theme_selected') == 0
    with guide.step('Open the shooting menu with the saved appearance'):
        camera.press('menu', navigation=True, capture=False)
        camera.wait_until(lambda: camera.word('xpp_menu_status')
                          or camera.word('xpp_menu_dynamic_choices_used'),
                          'X-T20 menu enrollment')
        status = camera.word('xpp_menu_status')
        assert status == 0, f'XPP menu enrollment failed with status {status:#x}'

        for table_id, symbol in ((46, 'color_chrome_effect_item'),
                                 (48, 'shape_desqueeze_item'),
                                 (243, 'eye_sensor_delay_item'),
                                 (243, 'menu_animations_item')):
            menu = camera.menu_graph
            address = next(node['address'] for node in menu.nodes.values()
                           if node['table_id'] == table_id)
            row_key = camera.mod_menu.row_key(camera.symbols[symbol])
            rows = menu._table(address)['rows']
            assert row_key is not None, symbol
            assert any(row['value'] == row_key and row['child'] for row in rows), (symbol, rows)
