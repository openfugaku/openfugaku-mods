"""A recipe's clarity number sets CLARITY, through the recipe list on native
input."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.target import built

from decomp.mods.recipes.walkthroughs import _fixtures
from decomp.mods.recipes.walkthroughs._helpers import (action, menu_item_key, on_page, open_root, status,
                                                       wait_card)

CARD = dict(_fixtures.WRITABLE_CARD)
CARD['FUJIMOD/CSETTING/' + _fixtures.filename(1)] = json.dumps(
    dict(_fixtures.document(1), clarity=-2), separators=(',', ':')).encode('ascii')


def _clarity(camera):
    value = camera.word(camera.symbols['clarity_value'])
    return value - (1 << 32) if value >> 31 else value


def _load_fixture_recipe(camera, guide, slot):
    open_root(camera, guide)
    if status(camera)['current'] >= 0:
        action(camera, guide, 'recipes_root_unselect')
        camera.wait_until(lambda: status(camera)['current'] == -1, 'CURRENT cleared', seconds=10)
    favorite = menu_item_key(camera, f'recipes_root_c{slot}')
    with guide.step(f'Choose C{slot}'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == favorite, 20)
        camera.press('menu')
    camera.wait_until(lambda: on_page(camera, 'recipes_setting_page'), 'custom setting page drawn', seconds=10)
    action(camera, guide, 'recipes_setting_select')
    wait_card(camera)
    camera.return_to_shooting()


def recipe_clarity(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    assert _clarity(camera) == 0
    _load_fixture_recipe(camera, guide, 2)
    with guide.step('View CLARITY after loading the recipe'):
        assert _clarity(camera) == -2
    _load_fixture_recipe(camera, guide, 1)
    with guide.step('View CLARITY after loading a recipe without clarity'):
        assert _clarity(camera) == 0, 'a recipe without clarity sets 0'


# The recipes mod is not built for every body (the X-E2S).
if built('recipes'):
    recipe_clarity = card_files(CARD)(walkthrough('Load a recipe with clarity -2, then one without')(recipe_clarity))
else:
    del recipe_clarity
