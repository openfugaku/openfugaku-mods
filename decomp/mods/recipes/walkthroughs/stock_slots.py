"""The camera's own C1-C7 become CSETTING files on an SD card's first
complete catalog read, except slots that hold a new camera's values."""
import json

from tools.walkthroughs.card_json import card_json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, replacement_card

from decomp.mods.recipes.import_recipe import file_value
from ._fixtures import LIBRARY_CARD, filename
from ._helpers import (assigned_file, at_shooting_menu, back_to_root, catalog, choose_list_row, choose_row, confirm_replace, mapping,
                       open_favorite, open_library_list, open_root, page_action, wait_card)


@card_files(LIBRARY_CARD)
@walkthrough('The camera\'s non-default C slots become settings on a new SD card')
def stock_import(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=10)
    with guide.step('Every C slot is pinned, so nothing is copied'):
        assert len(catalog(camera)) == 10
        assert mapping(camera)['recipes']['stock_imported'] is True
    open_root(camera, guide)
    open_library_list(camera, guide)
    with guide.step('Open Recipe 08'):
        choose_list_row(camera, 0)
        camera.press('menu')
    page_action(camera, guide, 'recipes_setting_move_a')
    with guide.step('Choose C3'):
        choose_row(camera, 3)
    camera.press('menu')
    confirm_replace(camera, guide, 3)
    wait_card(camera)
    back_to_root(camera)
    open_favorite(camera, guide, 3)
    page_action(camera, guide, 'recipes_setting_move_a')
    wait_card(camera)
    # The menu redraws a moment after the write, as in confirm_replace.
    camera.advance(500_000_000)
    with guide.step('C3 is unpinned and holds Recipe 08\'s values'):
        assert assigned_file(camera, 3) == ''
        assert mapping(camera)['recipes'].get('c3', '') == ''
    back_to_root(camera)
    camera.press('back')
    camera.wait_until(lambda: at_shooting_menu(camera), 'root left', seconds=10)
    with guide.fixture('Turn POWER off, insert a new FujiMod SD card and turn it on'):
        camera.power_cycle(card_medium=replacement_card(camera), card_present=True)
    wait_card(camera, count=1)
    with guide.step('C3 became CUSTOM 3; the default slots stayed empty'):
        row, = catalog(camera)
        assert row['name'] == 'CUSTOM 3', row
        assert [assigned_file(camera, slot) for slot in range(1, 8)] == ['', '', row['file'], '', '', '', '']
        saved = mapping(camera)['recipes']
        assert saved['c3'] == row['file'] and saved['stock_imported'] is True, saved
        document = json.loads(camera.card_file(f'FUJIMOD/CSETTING/{row["file"]}'))
        assert document['name'] == 'CUSTOM 3' and file_value(document, 'iso') == '400', document
        assert filename(7) != row['file']
