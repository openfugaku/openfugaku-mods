"""LEICA X: native selection in the shooting menu, Fn, Q and recipes, with the
its card file on the card and built in
with no card files; recall of the preloaded LEICAX recipe."""
from tools.walkthroughs.card_json import card_json
from tools.walkthroughs.applicability import needs_built, needs_linked
from tools.walkthroughs.films.catalog import CARD_LOADER
from copy import deepcopy
from tools.walkthroughs.films.choices import film_setting
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.films.leica_x import FILM, RECIPE, SLOT
from decomp.mods.recipes.walkthroughs._helpers import (action, catalog as recipe_catalog,
    choose_item, choose_row, on_page, open_edit_row, open_library, open_root, shooting_film, tree_shown,
    wait_card)
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.films.effects import photo_workflow
from tools.walkthroughs.films.observe import (sources, wait_loaded, loaded_ids, card_recipe, open_film_fn, published_builtins,
    open_film_q, assert_recipe_applied)
from tools.walkthroughs.films.choices import picker_order
from tools.walkthroughs.films.selection import picker, selected_film



# No film files: LEICA X is a built-in card film; ACROS are native films 20-23.
RECIPE_FILE = 'REC00000.JSN'
BUILTIN_FILES = {f'FUJIMOD/RECIPES/{RECIPE_FILE}': b'{"name":"Film order","film_simulation":"Provia"}',
                 'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]},"recipes":{},"recipe_marks":{"hidden":""}}\n'}
# LEICA X's card file, still copied to the card.
LEICA_FILES = {f'FUJIMOD/FILMS/{FILM.name}': FILM.read_bytes(), **BUILTIN_FILES}
BUILTIN_IDS = (SLOT,)


def _expectations(camera):
    linked = catalog(camera)
    base = next(recipe for film, recipe in zip(linked.sources, sources(camera))
                if film.slug.replace('_', '-') == 'classic-chrome')
    doc = card_json(FILM.read_text())
    expected = dict(deepcopy(base), matrix=doc['matrix'], chroma=doc['chroma'])
    native = picker(camera)
    option = native['values'].index(SLOT)
    key = native['keys'][option]
    keys = [film.key for film in picker_order(camera)]
    return expected, native, option, key, keys, keys.index(key)


def _select_and_photograph(camera, guide, old_files):
    # Isolate the card film here. The Color Chrome guides qualify the post-pass.
    for item, symbol in (('color_chrome_effect_item', 'color_chrome_effect'),
                         ('color_chrome_blue_item', 'color_chrome_blue')):
        if symbol in camera.symbols:
            apply_menu_choice(camera, guide, item, 0, 'OFF')
            assert camera.word(camera.symbols[symbol]) == 0
    # Return to REC before awaiting the card loads; returns at once if already in REC.
    camera.return_to_shooting()
    wait_loaded(camera, BUILTIN_IDS if old_files else [])
    camera.wait_until(lambda: loaded_ids(camera, builtins=True) == published_builtins(camera),
                      'built-in card films published once each', seconds=15)
    camera.set_focus_mode('mf')
    expected, native, option, key, keys, boundary = _expectations(camera)
    if old_files:
        assert camera.card_file(f'C:/FUJIMOD/FILMS/{FILM.name}') == FILM.read_bytes()
    assert card_recipe(camera, SLOT) == expected
    camera.return_to_shooting()
    row = film_setting(camera)
    with guide.step(t'Choose {row.path()}'):
        camera.select_menu_item(row)
    camera.open_menu_item(row)
    menu = camera.menu()
    assert menu['pointer'] == native['node'] and menu['setting_id'] == native['setting']
    # Position is independent of card ID: LEICA X precedes Neutral and the monochrome group.
    assert [row['value'] for row in menu['raw_items']] == keys
    assert all(keys.index(k) > boundary for k in (7, 9, 8, 10, 5))
    with guide.step('Choose LEICA X'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == keys[boundary-1], len(keys)+1)
        camera.press('down', navigation=True)
        assert camera.menu()['selected_item']['value'] == key
        camera.press('down', navigation=True)
        assert camera.menu()['selected_item']['value'] == keys[boundary+1]
        camera.press('up', navigation=True)
        assert camera.menu()['selected_item']['value'] == key
    camera.press('menu')
    camera.return_to_shooting()
    assert selected_film(camera) == SLOT

    def verify(camera, guide):
        photo_workflow(camera, guide, value=SLOT, label='LEICA X', expected_recipe=expected)
    camera.verify_option('film_picker', option, verify)


@needs_linked(CARD_LOADER)
@card_files(LEICA_FILES)
@still_capture_inputs
@walkthrough('Select and photograph with LEICA X, its card file present')
def optional_leica_x(camera, guide):
    _select_and_photograph(camera, guide, old_files=True)


@card_files(BUILTIN_FILES)
@still_capture_inputs
@walkthrough('Select and photograph with the built-in LEICA X, no card files')
def builtin_leica_x(camera, guide):
    _select_and_photograph(camera, guide, old_files=False)


# The preloaded LEICAX recipe names its film by the old card file name,
# 213LEICA.JSN; the built-in keeps that identity, so it loads with no film file.
@needs_built('recipes')
@card_files({'FUJIMOD/RECIPES/' + RECIPE.name: RECIPE.read_bytes(),
             'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n'})
@still_capture_inputs
@walkthrough('Recall the LEICAX recipe with the built-in LEICA X')
def builtin_leicax_recipe(camera, guide):
    wait_loaded(camera, [])
    camera.wait_until(lambda: loaded_ids(camera, builtins=True) == published_builtins(camera),
                      'built-in card films published once each', seconds=15)
    wait_card(camera, count=1)
    camera.set_focus_mode('mf')
    expected = _expectations(camera)[0]
    rows = recipe_catalog(camera)
    index = next(i for i, row in enumerate(rows) if row['file'] == RECIPE.name)
    open_root(camera, guide)
    open_library(camera, guide, 0)
    wait_card(camera)
    with guide.step('Choose LEICA X'):
        assert rows[index]['folder'] == 1 and rows[index]['film'] == SLOT, rows[index]
        choose_item(camera, 'recipes_setting_select')
        camera.press('menu')
    wait_card(camera)
    camera.return_to_shooting()
    with guide.step('View LEICA X loaded from the recipe'):
        loaded = bytes(camera.board.read_memory(camera.symbols['recipes_loaded_file'], 13, 0)).split(b'\0')[0]
        assert loaded.decode() == RECIPE.name, loaded
        assert shooting_film(camera) == SLOT
        assert selected_film(camera) == SLOT
        assert_recipe_applied(camera, expected)


@needs_linked(CARD_LOADER)
@card_files(LEICA_FILES)
@still_capture_inputs
@walkthrough('Select optional LEICA X in Fn and Q', start_from=optional_leica_x)
def optional_leica_x_fn_q(camera, guide):
    expected, native, option, key, keys, boundary = _expectations(camera)
    # Assign Film Simulation to Fn using native input, then select across the
    # same color/monochrome boundary. No guest settings or table writes.
    assignment = camera.symbols['x70_qfn_native_assignment_node']
    with guide.step('Assign Film Simulation to Fn'):
        camera.hold_until('fn', lambda menu: menu['pointer'] == assignment
                          and menu['selected_item'] is not None and bool(menu['raw_items']))
        camera.until('down', lambda menu: menu['selected_item']['value'] == 8, 64)
    camera.press('menu')
    camera.return_to_shooting()
    open_film_fn(camera)
    assert [row['value'] for row in camera.menu()['raw_items']] == keys
    with guide.step('Choose LEICA X in Fn'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == keys[boundary-1], len(keys)+1)
        camera.press('down', navigation=True)
        assert camera.menu()['selected_item']['value'] == key
    camera.press('menu')
    camera.return_to_shooting()
    with guide.step('View LEICA X after Fn'):
        assert selected_film(camera) == SLOT
        assert_recipe_applied(camera, expected)

    tile = open_film_q(camera)
    with guide.step('Choose LEICA X in Q'):
        camera.select_q_tile(tile//4+1, tile%4+1)
        # Step to the next row and back to prove that LEICA X precedes Neutral.
        camera.dial(1)
        assert selected_film(camera) == (19 if 19 in keys else 7)
        camera.dial(-1)
        assert selected_film(camera) == SLOT
    camera.half_press_shutter()
    with guide.step('View LEICA X after Q'):
        assert selected_film(camera) == SLOT
        assert_recipe_applied(camera, expected)


@needs_built('recipes')
@needs_linked(CARD_LOADER)
@card_files(LEICA_FILES)
@still_capture_inputs
@walkthrough('Select optional LEICA X for a recipe', start_from=optional_leica_x_fn_q)
def optional_leica_x_recipe(camera, guide):
    expected, native, option, key, keys, boundary = _expectations(camera)
    wait_card(camera, count=1)
    open_root(camera, guide)
    open_library(camera, guide, 0)
    wait_card(camera)
    action(camera, guide, 'recipes_setting_edit')
    camera.wait_until(lambda: on_page(camera, 'recipes_edit_page'), 'EDIT/CHECK open', seconds=10)
    open_edit_row(camera, 2)
    visible = sum(state != 3 for state in camera.menu()['item_statuses'])
    assert visible == len(keys), 'Recipe film choices must include the installed card films'
    # The tree lists EDIT/CHECK's rows as computed rows: its choice is applied
    # through the row's action, and no record's commit stands for it.
    tree = tree_shown(camera)
    with guide.step('Choose LEICA X for the recipe'):
        choose_row(camera, boundary-1)
        camera.press('down', navigation=True)
        assert camera.menu()['selected_item']['value'] == boundary
    camera.press('menu')
    camera.wait_until(lambda: not camera.menu_is_open() or on_page(camera, 'recipes_edit_page'),
                      'recipe film applied', seconds=10)
    wait_card(camera)

    def verify_recipe_choice(camera, guide):
        with guide.step('View LEICA X in the recipe'):
            saved = card_json(camera.card_file('FUJIMOD/RECIPES/' + RECIPE_FILE))
            assert saved['film_simulation'] == FILM.name, saved
            assert selected_film(camera) == SLOT
    if tree:
        verify_recipe_choice(camera, guide)
    else:
        camera.verify_option('recipes_edit_row_2', boundary, verify_recipe_choice)
