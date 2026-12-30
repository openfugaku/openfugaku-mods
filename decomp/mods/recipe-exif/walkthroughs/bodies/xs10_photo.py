"""X-S10 3.11: I.Q. > RECIPE IN EXIF writes the recipe chosen in I.Q. > RECIPES, and the settings in use, into each
saved JPEG as its EXIF UserComment; OFF saves the photo as stock does.

The X-Processor 4 part (lib/picture-metadata/xp4/user-comment) observes the stock Exif IFD writer (exif_ifd_write 0x01195a50) and fills its
UserComment row's 256 source bytes (src + 0x198) with the text of lib/recipe-comment,
from the settings it reads back (RecipesXp4_readCurrent) and the name of the recipe whose settings they still are
(RecipesXp4_nameOfSettings). recipe_in_photo applies one recipe through the stock RECIPES popup (as the recipes X-S10
guides do), takes a photo with RECIPE IN EXIF OFF and one with it ON, and reads each JPEG from the emulated SD card: OFF
leaves no FujiMod comment and the adapter writes nothing; ON gives the recipe's name and every setting it applied. The
camera then opens the ON photo in playback.

changed_recipe takes photos with the recipe, with COLOR changed on its stock row, with COLOR put back and with CLARITY
changed, a setting recipes has no value for on the X-S10: the loaded recipe keeps its name with a trailing `*` once
any setting differs, and loses the `*` when the setting is put back. added_film takes one with a film film-sims adds,
which stock holds as the recipe's PROVIA: it marks the recipe edited (`*`) and drops PROVIA. Applying the recipe again
then puts PROVIA in use, in the next photo too.

The still path is the declared still-develop stand-in with no lens (SHOOT WITHOUT LENS ON, the mode dial at M, manual
focus: the X-S10 adapter's still setup). The sensor frame is the declared scene, not a photograph; only the JPEG's
Exif block is checked.

A build that links Focalized UI opens its Focal page on MENU/OK in place of the stock menu. There the recipe is
applied on the Focal page's RECIPES picker through the recipes X-T3 guide's chooser steps, and RECIPE IN EXIF is
chosen on its I.Q. tab row (`emulator.viewer.xs10_311.focal_nav`); the checks are the same."""
import importlib.util
import json
from pathlib import Path

from fujimod.walkthroughs import walkthrough
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.fixtures import card_files, still_capture_inputs

from decomp.mods.recipes.import_recipe import file_document
from decomp.mods.recipes.walkthroughs.keypad import apply_readback as stock
from decomp.mods.recipes.walkthroughs.keypad import menu as shared
from emulator.viewer.xs10_311.stock_paths import open_table_holding

ITEM = 'recipe_exif_item'
# (caption, popup row, recipe_exif_enabled): the row's choices in order (recipe_exif.c).
ON, OFF = ('ON', 0, 1), ('OFF', 1, 0)
IMAGE_QUALITY, ROW = 'IMAGE QUALITY SETTING', 'RECIPE IN EXIF'   # the Focal tab listing the row, and its caption

_spec = importlib.util.spec_from_file_location(
    'recipe_exif_inspect_comment', Path(__file__).resolve().parents[2] / 'inspect_comment.py')
inspect_comment = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(inspect_comment)

FOLDER = 'FUJIMOD/RECIPES'
# Two recipes, so that the one checked can be applied off another (MENU/OK on the popup's held row applies nothing).
BASE = file_document({'v': 1, 'name': 'Exif base', 'film_simulation': 'Provia', 'dynamic_range': 'dr100',
        'white_balance': 'auto', 'white_balance_red': 0, 'white_balance_blue': 0,
        'highlight': 0, 'shadow': 0, 'color': 0, 'sharpness': 0, 'high_iso_nr': 0})
RECIPE = file_document({'v': 1, 'name': 'Exif Negative', 'film_simulation': 'Classic Negative', 'dynamic_range': 'dr200',
          'white_balance': 'daylight', 'white_balance_red': 3, 'white_balance_blue': -2,
          'grain_roughness': 'strong', 'grain_size': 'large', 'color_chrome_effect': 'weak',
          'highlight': -1, 'shadow': 1, 'color': 2, 'sharpness': -1, 'high_iso_nr': -2})
FILES = {f'{FOLDER}/EXIFBASE.JSN': json.dumps(BASE).encode('ascii'),
         f'{FOLDER}/EXIFNEG.JSN': json.dumps(RECIPE).encode('ascii')}
# The recipe's name as the RECIPES row shows it (recipes/xp4 keeps a recipe's name as its uppercase menu label) and
# its settings as the camera shows them.
EXPECTED = ('FujiMod Recipe: EXIF NEGATIVE | Classic Neg. | DR200 WB Daylight R+3 B-2 H-1 S+1 C+2 Sharp-1 NR-2 '
            'Grain Strong/Large CC Weak')
BASE_EXPECTED = 'FujiMod Recipe: EXIF BASE | Provia | DR100 WB Auto'
NOSTALGIC = 0x20    # the first film film-sims adds (lib/films/three-film-choice FILM_BODY_FIRST), its FILM SIMULATION key


def _focal(camera):
    """Whether the build links Focalized UI: MENU/OK then opens its Focal page, not the stock menu."""
    return getattr(camera, 'focalized_ui_menu', None) is not None


def _focal_page(camera):
    """The Focal page open on its I.Q. tab; returns the X-S10 navigation."""
    from emulator.viewer.xs10_311 import focal_nav as nav
    nav.open_page(camera)
    tab = nav.tab_index(camera, IMAGE_QUALITY)
    if nav.state(camera).tab != tab:
        nav.rail_to(camera, tab)
    return nav


def _close_focal(camera, nav):
    nav.close_page(camera)
    assert camera.focal_health().error == 0
    record = camera.catalog.modes['record']
    camera.wait_until(lambda: not camera.menu_open() and camera.mode() == record and camera._drawn(),
                      'a drawn REC screen after the Focal page', seconds=5)


def _verify(choice):
    label, _, stored = choice

    def verify(camera, guide):
        with guide.step(f'RECIPE IN EXIF is {label}'):
            assert camera.mod_value('recipe_exif_enabled') == stored, camera.mod_value('recipe_exif_enabled')
    return verify


def _choose_focal(camera, guide, choice):
    """I.Q. > RECIPE IN EXIF on the Focal page, then the page closed."""
    label, row, _ = choice
    nav = _focal_page(camera)
    with guide.step('Choose I.Q. > RECIPE IN EXIF'):
        nav.open_picker(camera, ROW)
    nav.move_choice(camera, row)
    assert nav.choice_label(camera) == label, (row, nav.choice_label(camera))
    with guide.step(f'Choose {label}'):
        nav.apply_choice(camera, row)
    nav.wait_row_shows(camera, ROW, label)
    camera.verify_option(ITEM, row, _verify(choice))
    _close_focal(camera, nav)


def _choose(camera, guide, menu, choice):
    """I.Q. > RECIPE IN EXIF through the stock popup, then the menu closed."""
    if _focal(camera):
        return _choose_focal(camera, guide, choice)
    label, row, _ = choice
    menu.open()
    with guide.step('Choose I.Q. > RECIPE IN EXIF'):
        page = open_table_holding(camera, menu, ITEM)
        menu.highlight(ITEM)
    menu.enter(ITEM)
    with guide.step(f'Choose {label}'):
        menu.highlight_choice(row)
    menu.apply(page)
    camera.verify_option(ITEM, row, _verify(choice))
    menu.close()


def _set(camera, guide, menu, caption, setting, value=None, key=None):
    """A stock I.Q. setting through its own row: the choice whose conversion row holds `value`, or picker key `key`."""
    setting = camera.setting_name(setting)
    if key is None:
        key = stock._row_of(stock._conv(camera, setting), value)
    if _focal(camera):
        nav = _focal_page(camera)
        opened = nav.open_picker(camera, caption)
        for step in range(opened.choices):
            if nav.state(camera).choice_key == key:
                break
            nav.move_choice(camera, (opened.choice + 1 + step) % opened.choices)
        assert nav.state(camera).choice_key == key, (caption, key)
        shown = nav.choice_label(camera)
        with guide.step(f'Set {caption} to {shown}'):
            nav.apply_choice(camera, nav.state(camera).choice)
        nav.wait_row_shows(camera, caption, shown)
        return _close_focal(camera, nav)
    menu.open()
    page = open_table_holding(camera, menu, ITEM)
    table, = stock._path(camera, page, setting)
    menu.move_to(stock._children(camera, page).index(table))
    assert menu.open_highlighted() == table
    with guide.step(f'Set {caption}'):
        menu.highlight_choice(menu.keys().index(key))
    menu.apply(page)
    menu.close()


def _apply_recipe(camera, guide, menu, wanted=RECIPE):
    recipes = shared.Recipes(camera)
    names = recipes.names()
    assert sorted(names) == sorted(recipe['name'].upper() for recipe in (BASE, RECIPE)), names
    recipe = names.index(wanted['name'].upper())
    assert _focal(camera), 'the recipe is chosen on the Focal page'
    _apply_recipe_focal(camera, guide, recipes, names, recipe)


def _apply_recipe_focal(camera, guide, recipes, names, recipe):
    """The recipe through the Focal page's RECIPES picker. Two recipes list on one page, so a recipe's choice slot is
    its catalog index (the recipes X-T3 guide's page_rows)."""
    nav = _focal_page(camera)
    nav.goto_row(camera, 'RECIPES')
    with guide.step('Open I.Q. > RECIPES'):
        assert shared._open(camera, recipes, names) == 0
    if nav.state(camera).picker_current == recipe:     # OK on the held choice applies nothing: apply the other first
        shared._apply(camera, guide, recipes, names, 1 - recipe, 1 - recipe)
        shared._open(camera, recipes, names)
    shared._apply(camera, guide, recipes, names, recipe, recipe)
    _close_focal(camera, nav)


def _shoot(camera, guide, text):
    """One full press; the saved JPEG's bytes, the adapter's write count before and after, and the photo."""
    before = camera.mod_value('FM_UserComment_writes')
    with guide.step(text):
        photo = camera.take_photo()
    data = CardFiles.for_board(camera.board).read(photo['path'].removeprefix('C:'))
    return data, before, camera.mod_value('FM_UserComment_writes'), photo


def _prepare(camera):
    """The camera ready for a photo, and its stock menu."""
    from emulator.viewer.xt4_212.stock_menu import StockMenu
    camera.prepare_still_capture()
    camera.start_scene()
    camera.set_focus_mode('mf')
    assert camera.mod_value('recipe_exif_enabled') == ON[2], 'RECIPE IN EXIF starts ON'
    return StockMenu(camera)


def _check(camera, guide, text, what, expected):
    """One photo, whose comment must be `expected`."""
    data, before, after, _ = _shoot(camera, guide, text)
    comment = inspect_comment.recipe_comment(data)
    guide.report.setdefault('recipe_comments', []).append(comment)
    with guide.step(what):
        assert after > before, (before, after)
        assert comment == expected, comment


@still_capture_inputs
@card_files(FILES)
@walkthrough('Write the applied recipe into each photo on the X-S10', role='test')
def recipe_in_photo(camera, guide):
    menu = _prepare(camera)
    _apply_recipe(camera, guide, menu)

    _choose(camera, guide, menu, OFF)
    data, before, after, _ = _shoot(camera, guide, 'Take a photo with RECIPE IN EXIF off')
    off = inspect_comment.recipe_comment(data)
    with guide.step('The photo has no FujiMod comment'):
        assert after == before, (before, after)
        assert off is None, off     # stock's own blank UserComment row reads as none

    _choose(camera, guide, menu, ON)
    data, before, after, photo = _shoot(camera, guide, 'Take a photo with RECIPE IN EXIF on')
    comment = inspect_comment.recipe_comment(data)
    guide.report['recipe_comment'] = comment
    expected = EXPECTED
    with guide.step('The photo carries the recipe and its settings'):
        assert after > before, (before, after)
        assert comment == expected, comment
        assert camera.mod_value('FM_UserComment_lastLength') == 8 + len(comment)
        assert len(comment) + 8 <= 248, len(comment)
    with guide.step('Press playback to view the photo'):
        playback = camera.enter_playback(photo)
        assert playback['path'] == photo['path'], playback
    camera.return_to_shooting()


@still_capture_inputs
@card_files(FILES)
@walkthrough('Mark the recipe in a photo as edited while its settings are changed', role='test')
def changed_recipe(camera, guide):
    menu = _prepare(camera)
    _apply_recipe(camera, guide, menu)
    recipe = EXPECTED
    edited = recipe.replace(RECIPE['name'].upper(), RECIPE['name'].upper() + '*')
    _check(camera, guide, 'Take a photo with the recipe', 'The photo names the recipe', recipe)

    _set(camera, guide, menu, 'COLOR', 'UI_SETP_STILLCOLOR', 10)
    _check(camera, guide, 'Take a photo with COLOR changed', 'The photo marks the recipe as edited',
           edited.replace(' C+2 ', ' C+1 '))

    _set(camera, guide, menu, 'COLOR', 'UI_SETP_STILLCOLOR', 20)
    _check(camera, guide, 'Take a photo with COLOR put back', 'The photo names the recipe without a star', recipe)

    _set(camera, guide, menu, 'CLARITY', 'UI_SETP_CLARITY', 10)
    _check(camera, guide, 'Take a photo with CLARITY changed', 'The photo marks the recipe as edited', edited)
    camera.return_to_shooting()


@still_capture_inputs
@card_files(FILES)
@walkthrough('Mark the recipe edited and omit PROVIA with an added film', role='test')
def added_film(camera, guide):
    menu = _prepare(camera)
    _apply_recipe(camera, guide, menu, BASE)
    _set(camera, guide, menu, 'FILM SIMULATION', 'UI_SETP_FILM_SIM', key=NOSTALGIC)
    assert camera.mod_value('film_choice_key') == NOSTALGIC
    _check(camera, guide, 'Take a photo with NOSTALGIC Neg.', 'The photo marks the recipe edited and omits PROVIA',
           BASE_EXPECTED.replace(BASE['name'].upper(), BASE['name'].upper() + '*').replace(' | Provia', ''))

    _apply_recipe(camera, guide, menu, BASE)
    with guide.step('The recipe puts PROVIA in use'):
        assert camera.mod_value('film_choice_key') == 0, hex(camera.mod_value('film_choice_key'))
    _check(camera, guide, 'Take a photo with the recipe', 'The photo names the recipe and PROVIA', BASE_EXPECTED)
    camera.return_to_shooting()
