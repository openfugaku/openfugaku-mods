"""X-S10 3.11: I.Q. > RECIPES opens on its first row while no recipe is in use, and MENU/OK there applies that recipe.

The list has no current row then (the row above it reads ---). It used to say that the first row was the current one,
and MENU/OK on the current row changes nothing, so the first recipe, or the only one, could not be applied without
moving the cursor away and back.

Both guides read the camera's stored settings (apply_readback.py names their places) and the picture, not only the
menu: MENU/OK on the first row stores the recipe's values. MENU/OK on the recipe in use, the row the list opens on
from then on, writes nothing."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from decomp.mods.recipes.import_recipe import file_document
from decomp.mods.recipes.walkthroughs.keypad import apply_readback as readback
from decomp.mods.recipes.walkthroughs.keypad import menu as shared
from emulator.viewer.xs10_311 import focal_nav as nav

IMAGE_QUALITY = 'IMAGE QUALITY SETTING'


def _recipe(name, film, dynamic_range, color):
    return json.dumps(file_document({
        'v': 1, 'name': name, 'film_simulation': film, 'dynamic_range': dynamic_range, 'white_balance': 'auto',
        'white_balance_red': 0, 'white_balance_blue': 0, 'highlight': 0, 'shadow': 0, 'color': color,
        'sharpness': 0, 'high_iso_nr': 0})).encode('ascii')


# Name: (file, the values fields.c applies: film code, dynamic range, color x10). None is a value of a new camera.
VALUES = {
    'FIRST': ('RFIRST.JSN', _recipe('First', 'Classic Negative', 'dr200', 2), (0x11, 200, 20)),
    'SECOND': ('RSECOND.JSN', _recipe('Second', 'Velvia', 'dr100', -2), (2, 100, -20)),
    'THIRD': ('RTHIRD.JSN', _recipe('Third', 'Astia', 'dr400', 1), (3, 400, 10)),
}
SETTINGS = 'UI_SETP_FILM_SIM', 'UI_SETP_DRANGE', 'UI_SETP_STILLCOLOR'


def _files(*names):
    return {f'{readback.FOLDER}/{VALUES[name][0]}': VALUES[name][1] for name in names}


def _wanted(camera, name):
    """The stored bytes of the recipe's values: c0 of the conversion row that holds each."""
    out = []
    for setting, value in zip(SETTINGS, VALUES[name][2], strict=True):
        rows = readback._conv(camera, camera.setting_name(setting))
        out.append(rows[readback._row_of(rows, value)][0] & 0xff)
    return out


def _held(camera):
    store = readback._store(camera)
    return [readback._stored(store, readback.STORED[setting], 1) for setting in SETTINGS]


def _open(camera, recipes, names):
    nav.goto_row(camera, 'RECIPES')
    assert shared._open(camera, recipes, names) == 0
    return nav.state(camera).choice


def _applies_first(camera, guide, names):
    if camera.control_position('mode_dial') != 'M':
        camera.set_mode_dial('M')   # AUTO keeps values of its own
    recipes = shared.Recipes(camera)
    assert recipes.names() == names, recipes.names()
    first = names[0]
    assert _held(camera) != _wanted(camera, first), _held(camera)
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, IMAGE_QUALITY))
    assert nav.row_values(camera, ['RECIPES']) == {'RECIPES': '---'}
    with guide.step('Open RECIPES with no recipe in use: the list opens on its first row'):
        assert _open(camera, recipes, names) == 0
    opened = nav.state(camera)
    with guide.step(f'MENU/OK on the first row applies {first}'):
        nav.apply_choice(camera, 0)
        camera._run_for(500_000_000)
    assert nav.state(camera).apply_count == opened.apply_count + 1, (
        f'MENU/OK applied nothing: the list says row {opened.picker_current} is in use, and the camera holds '
        f'{_held(camera)}, not {_wanted(camera, first)}')
    nav.wait_row_shows(camera, 'RECIPES', first)
    camera.wait_until(lambda: _held(camera) == _wanted(camera, first), f'the settings of {first}')
    assert opened.picker_current >= opened.choices, opened.picker_current
    assert recipes.applied() == (0, first), recipes.applied()
    return recipes


def _held_row_writes_nothing(camera, guide, recipes, names, name):
    row, before, store = names.index(name), nav.state(camera).apply_count, readback._store(camera)
    with guide.step(f'Open RECIPES again: it opens on {name}, the recipe in use'):
        assert _open(camera, recipes, names) == row
    assert nav.state(camera).picker_current == row
    with guide.step(f'MENU/OK on {name} changes nothing'):
        nav.apply_choice(camera, row)
    camera._run_for(500_000_000)
    after = readback._store(camera)
    changed = [hex(at) for at in range(len(store)) if store[at] != after[at]]
    assert nav.state(camera).apply_count == before and not changed, (nav.state(camera).apply_count, before, changed)
    assert recipes.applied() == (row, name), recipes.applied()


def _picture(camera, guide, name):
    nav.close_page(camera)
    with guide.step(f'The shooting screen with {name}'):
        assert _held(camera) == _wanted(camera, name), _held(camera)
    assert camera.focal_health().error == 0, camera.focal_health()


@card_files(_files('FIRST'))
@walkthrough('Apply the only recipe from the row RECIPES opens on, on the X-S10', role='test')
def only_recipe(camera, guide):
    recipes = _applies_first(camera, guide, ['FIRST'])
    _held_row_writes_nothing(camera, guide, recipes, ['FIRST'], 'FIRST')
    _picture(camera, guide, 'FIRST')


@card_files(_files('FIRST', 'SECOND', 'THIRD'))
@walkthrough('Apply the first of three recipes from the row RECIPES opens on, on the X-S10', role='test')
def first_of_three(camera, guide):
    names = ['FIRST', 'SECOND', 'THIRD']
    recipes = _applies_first(camera, guide, names)
    _held_row_writes_nothing(camera, guide, recipes, names, 'FIRST')
    assert _open(camera, recipes, names) == 0
    with guide.step('Move to THIRD and leave with DISP/BACK: FIRST stays in use'):
        nav.move_choice(camera, 2)
        camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the list closed')
    assert _held(camera) == _wanted(camera, 'FIRST') and recipes.applied() == (0, 'FIRST')
    assert _open(camera, recipes, names) == 0
    with guide.step('Choose THIRD'):
        nav.apply_choice(camera, 2)
        camera.wait_until(lambda: _held(camera) == _wanted(camera, 'THIRD'), 'the settings of THIRD')
    _held_row_writes_nothing(camera, guide, recipes, names, 'THIRD')
    _picture(camera, guide, 'THIRD')
