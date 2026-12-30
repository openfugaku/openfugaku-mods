"""RECIPE IN EXIF: the active recipe's name and settings in each saved JPEG."""
from tools.walkthroughs.card_json import card_json
import importlib.util
import json
from pathlib import Path

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.exposure import choose_iso
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.framing.size import choose_size
from tools.walkthroughs.sd_presentation import hide_sd_card, show_sd_card
from tools.walkthroughs.text_entry import shown_texts

from decomp.mods.recipes.import_recipe import file_document
from decomp.mods.recipes.walkthroughs import _fixtures, _helpers, _xpp

ITEM = 'recipe_exif_item'
LABELS = ('ON', 'OFF')

_spec = importlib.util.spec_from_file_location(
    'recipe_exif_inspect_comment', Path(__file__).resolve().parents[1]/'inspect_comment.py')
inspect_comment = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(inspect_comment)

RECIPE = file_document({
    'v': 1, 'name': "Reggie's Portra", 'film_simulation': 'Classic Chrome',
    'iso': 800, 'dynamic_range': 'dr400', 'white_balance': 'auto',
    'white_balance_red': 2, 'white_balance_blue': -4,
    'highlight': -1, 'shadow': 1, 'color': 2, 'sharpness': 0, 'high_iso_nr': 0,
    'grain_roughness': 'weak', 'grain_size': 'small',
    'color_chrome_effect': 'strong', 'color_chrome_fx_blue': 'off',
    'halation': {'strength': 'weak', 'color': 'warm'},
})
EXPECTED = ("FujiMod Recipe: Reggie's Portra | Classic Chrome | DR400 WB Auto R+2 B-4 H-1 S+1 C+2 "
            "Grain Weak/Small CC Strong Halation Weak")
CARD = dict(_fixtures.WRITABLE_CARD)
# The seven pinned files represent a card that has already imported its stock slots.
settings = card_json(CARD['FUJIMOD/SETTINGS.JSN'])
settings['recipes']['stock_imported'] = True
settings['recipe_marks']['hidden'] = ''
CARD['FUJIMOD/SETTINGS.JSN'] = json.dumps(settings).encode('ascii')
RECIPE_FILE = _fixtures.filename(0, legacy=True)
CARD['FUJIMOD/RECIPES/' + RECIPE_FILE] = json.dumps(RECIPE, separators=(',', ':')).encode('ascii')


def _choose(camera, guide, index):
    hide_sd_card(guide)
    item = ref(menu=ITEM)
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(f'Choose {LABELS[index]}'):
        select_choice(camera, index)
    camera.press('menu')
    camera.return_to_shooting()
    assert camera.word('recipe_exif_enabled') == (index == 0)


def _load_recipe_xpp(camera, guide):
    if _xpp.saved_recipes(camera).get('current') == RECIPE_FILE:
        return
    name = RECIPE['name']
    # An X-T20 recipe leaves ISO to the camera, which offers DR400 from ISO 800.
    choose_iso(camera, guide, 800)
    _xpp.open_root(camera, guide)
    _xpp.choose(camera, guide, 'BY NAME')
    camera.wait_until(lambda: name in _xpp.labels(camera), 'the library list', seconds=10)
    _xpp.choose(camera, guide, name)
    camera.wait_until(lambda: 'SELECT AS CURRENT' in _xpp.labels(camera), 'the setting page', seconds=10)
    _xpp.choose(camera, guide, 'SELECT AS CURRENT')
    camera.return_to_shooting()
    camera.wait_until(lambda: _xpp.saved_recipes(camera).get('current') == RECIPE_FILE,
                      'the EXIF recipe saved as CURRENT', seconds=15)


def _load_recipe(camera, guide):
    if _xpp.is_xpp(camera):
        return _load_recipe_xpp(camera, guide)
    prompt = 'Save Changes To Recipe 01?'
    if _helpers.current_file(camera) != RECIPE_FILE:
        _helpers.open_root(camera, guide)
        _helpers.open_library_file(camera, guide, RECIPE_FILE)
        _helpers.page_action(camera, guide, 'recipes_setting_select')
        camera.wait_until(
            lambda: _helpers.current_file(camera) == RECIPE_FILE or prompt in shown_texts(camera),
            'the selected recipe or its unsaved changes review', seconds=15)
        if _helpers.current_file(camera) != RECIPE_FILE:
            with guide.step('Choose Discard'):
                camera.press('down')
            camera.press('menu')
        camera.wait_until(lambda: _helpers.current_file(camera) == RECIPE_FILE,
                          'the EXIF recipe applied as CURRENT', seconds=15)
        _helpers.wait_card(camera, count=8)
        camera.return_to_shooting()
    camera.wait_until(lambda: _helpers.saved_current(camera, RECIPE_FILE),
                      'the EXIF recipe saved as CURRENT', seconds=15)
    with guide.step('View the loaded recipe'):
        loaded = bytes(camera.board.read_memory(camera.symbols['recipes_loaded_file'], 13, 0))
        assert loaded.split(b'\0')[0].decode() == RECIPE_FILE, loaded
        assert _helpers.current_file(camera) == RECIPE_FILE


def _shoot(camera, guide, text):
    with guide.step(text):
        photo = camera.take_photo()
        show_sd_card(camera, guide, photo=photo)
    return photo


def _comment(camera, photo):
    data = camera.card_file(photo['path'])
    return inspect_comment.recipe_comment(data)


def _check_decoded(camera, shown):
    if _xpp.is_xpp(camera):         # the X-Processor Pro player reports the picture it shows
        assert min(shown['dimensions']) > 0, shown
    else:
        assert shown['decoder'] and shown['resize'] and shown['main']


def _review(camera, guide, photo):
    """The camera's own playback and information screens decode the modified EXIF."""
    with guide.step('Press playback to view the photo'):
        playback = camera.enter_playback(photo)
        assert playback['path'] == photo['path']
        _check_decoded(camera, playback)
    with guide.step('Press DISP/BACK to show photo information'):
        information = camera.show_photo_information()
        assert information['path'] == photo['path']
        assert _xpp.is_xpp(camera) or information['info_display']
        _check_decoded(camera, information)
    camera.half_press_shutter()
    camera.return_to_shooting()


@still_capture_inputs
@card_files(CARD)
@walkthrough('Prepare a camera and recipes for the EXIF photographs')
def prepared(camera, guide):
    camera.prepare_still_capture()
    camera.set_focus_mode('mf')
    _helpers.wait_card(camera, count=8)
    choose_size(camera, guide, 2)


@walkthrough('Say Custom when no recipe is loaded', start_from=prepared)
def custom(camera, guide):
    if _xpp.is_xpp(camera):
        _xpp.open_root(camera, guide)
        _xpp.unselect(camera, guide)
    else:
        _helpers.open_root(camera, guide)
        _helpers.action(camera, guide, 'recipes_root_unselect')
        camera.wait_until(lambda: _helpers.current_file(camera) == '', 'CURRENT cleared', seconds=10)
        assert _helpers.status(camera)['current'] == -1
    camera.return_to_shooting()
    # ON is the boot default, so choosing it directly commits nothing and
    # verify_option sees no native commit. Move off and back so the ON choice
    # is a real native commit (a default needs a real commit too).
    _choose(camera, guide, 1)
    _choose(camera, guide, 0)

    def verify_custom(camera, guide):
        photo = _shoot(camera, guide, 'Take a photo without a recipe')
        comment = _comment(camera, photo)
        guide.report['recipe_comment'] = comment
        assert comment.startswith('FujiMod Recipe: Custom | '), comment
        assert len(comment) + 8 <= 248, len(comment)
        _review(camera, guide, photo)
    camera.verify_option(ITEM, 0, verify_custom)


@walkthrough('Leave photos unchanged with RECIPE IN EXIF off', start_from=prepared)
def disable(camera, guide):
    _choose(camera, guide, 1)

    def verify_off(camera, guide):
        _load_recipe(camera, guide)
        photo = _shoot(camera, guide, 'Take a photo with RECIPE IN EXIF off')
        assert _comment(camera, photo) is None
        _review(camera, guide, photo)
    camera.verify_option(ITEM, 1, verify_off)


@walkthrough('Save the loaded recipe in each photo', start_from=disable, role='hero', feature='recipe_exif',
             hero=ref(menu=ITEM))
def recipe_in_photo(camera, guide):
    _choose(camera, guide, 0)

    def verify_on(camera, guide):
        _load_recipe(camera, guide)
        photo = _shoot(camera, guide, 'Take a photo')
        comment = _comment(camera, photo)
        guide.report['recipe_comment'] = comment
        assert comment == EXPECTED, comment
        _review(camera, guide, photo)
    camera.verify_option(ITEM, 0, verify_on)
