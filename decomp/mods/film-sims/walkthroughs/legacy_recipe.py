"""A recipe file from builds that named the X70 calibration "Classic Negative X70"."""
from tools.walkthroughs.target import built
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.films.catalog import catalog as film_catalog
from tools.walkthroughs.films.choices import film_setting
from tools.walkthroughs.films.selection import selected_film

from decomp.mods.recipes.walkthroughs._fixtures import WRITABLE_CARD, document
from decomp.mods.recipes.walkthroughs._helpers import (STATUS_WORDS, action, catalog, open_library_file,
                                                       menu_item_key, open_root, shooting_film, status,
                                                       tree_shown, wait_card)

LEGACY_FILE = 'REC00007.JSN'
LEGACY_NAME = 'Old Classic Neg'
CLASSIC_NEGATIVE = 15


def _legacy_document():
    recipe = dict(document(7), name=LEGACY_NAME, film_simulation='Classic Negative X70')
    return json.dumps(recipe, separators=(',', ':')).encode('ascii')


if built('recipes'):
    @card_files({**{**WRITABLE_CARD, 'FUJIMOD/RECIPES/' + LEGACY_FILE: _legacy_document()}, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
    @walkthrough('Load a recipe that names Classic Negative X70', role='test')
    def legacy_recipe(camera, guide):
        wait_card(camera, count=8)
        camera.set_focus_mode('mf')
        rows = catalog(camera)
        index = next(i for i, row in enumerate(rows) if row['file'] == LEGACY_FILE)
        assert rows[index]['folder'] == 1, rows[index]
        assert rows[index]['film'] == CLASSIC_NEGATIVE, rows[index]
        assert shooting_film(camera) != CLASSIC_NEGATIVE
        open_root(camera, guide)
        open_library_file(camera, guide, LEGACY_FILE)
        # On entry the tree can report the first row before it has keyboard
        # focus. Down can either focus that row or advance to the next one.
        # Let action locate and verify SELECT AS CURRENT from either position.
        if tree_shown(camera):
            target = menu_item_key(camera, 'recipes_setting_select')
            assert target is not None, camera.menu()['raw_items']
            if camera.menu()['selected_item']['value'] < target:
                camera.press('down', navigation=True, capture=False)
        action(camera, guide, 'recipes_setting_select')
        wait_card(camera)
        guide.report['legacy_recipe_apply_report'] = [
            camera.word(camera.symbols['recipes_status'] + STATUS_WORDS * 4 + i*4) for i in range(16)]
        guide.report['legacy_recipe_immediate'] = dict(shooting_film=shooting_film(camera), selected_film=selected_film(camera))
        camera.return_to_shooting()
        observed = dict(shooting_film=shooting_film(camera), selected_film=selected_film(camera),
                        status=status(camera), loaded_file=bytes(camera.board.read_memory(
                            camera.symbols['recipes_loaded_file'], 13, 0)).split(b'\0', 1)[0].decode('ascii'))
        guide.report['legacy_recipe_load'] = observed
        with guide.step('View the loaded recipe'):
            assert observed['shooting_film'] == CLASSIC_NEGATIVE, observed
            assert observed['selected_film'] == CLASSIC_NEGATIVE, observed
        film = next(film for film in film_catalog(camera).films if film.value == CLASSIC_NEGATIVE)
        assert film.label == 'CLASSIC Neg.', film
        row = film_setting(camera)
        with guide.step(t'Choose {row.path()}'):
            camera.select_menu_item(row)
        camera.open_menu_item(row)
        with guide.step('CLASSIC Neg. is selected'):
            assert camera.menu()['selected_item']['value'] == film.key
        camera.press('back')
        camera.return_to_shooting()
        assert selected_film(camera) == CLASSIC_NEGATIVE
