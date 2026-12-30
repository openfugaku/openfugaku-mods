"""Save every film to the C1 custom setting, then load it again."""
from tools.walkthroughs.card_json import card_json
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.target import built, stock_setting_row
from tools.walkthroughs.films.selection import selected_film

from fujimod.walkthroughs import ref, walkthrough
from tools.emulator.prepare.card import CardBusy
from tools.walkthroughs.fixtures import card_files, ordinary_still_inputs

from tools.walkthroughs.films.catalog import CARD_FILES, catalog, target_builtins
from tools.walkthroughs.films.effects import photo_workflow
from tools.walkthroughs.films.observe import assert_recipe_applied, wait_loaded
from tools.walkthroughs.films.choices import choose_film, expected_recipe
from .prepared import CARD_FILMS, ordinary_films_ready


from decomp.mods.recipes.walkthroughs._helpers import (action, assigned_file, choose_item, choose_row,
                                                       on_page, open_favorite, open_library_file,
                                                       open_root, status, wait_card)
from tools.walkthroughs.text_entry import accept, focus_key
from tools.walkthroughs import saved_settings


def _read_json(camera, path):
    data = None
    def completed():
        nonlocal data
        try:
            data = camera.card_file(path)
        except CardBusy:
            return False
        return True
    camera.wait_until(completed, 'saved recipe on drained SD media', seconds=15)
    return card_json(data)


def _open_saved_recipe(camera, guide, file):
    open_root(camera, guide)
    for slot in range(1, 8):
        if assigned_file(camera, slot) == file:
            return slot, open_favorite(camera, guide, slot)
    open_library_file(camera, guide, file)
    return 0, camera._nodes()[camera.symbols['recipes_setting_page']]


def _sharpness_row(camera):
    """The SHARPNESS row: its key is per body (X70 0x1c, X100T 0x1b)."""
    return stock_setting_row('ui_shooting_menu_node', 'UI_SETP_SHARPNESS',
                             firmware=camera.catalog.firmware_id)


def sharpness(camera, guide, value):
    """Choose a live SHARPNESS value through its stock shooting row."""
    item = _sharpness_row(camera)
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(f'Choose sharpness {value}'):
        choose_row(camera, value)
    camera.press('menu')
    camera.return_to_shooting()


def _save_recipe(camera, guide):
    camera.return_to_shooting()
    file = assigned_file(camera, 1)
    if file:
        _open_saved_recipe(camera, guide, file)
        action(camera, guide, 'recipes_setting_save_changes')
        wait_card(camera)
    else:
        open_root(camera, guide)
        action(camera, guide, 'recipes_root_save_new')
        with guide.step('Choose C1'):
            choose_row(camera, 1)
        camera.press('menu')
        with guide.step('Accept the new recipe name'):
            focus_key(camera, lambda key: key['kind'] == 'return')
        accept(camera)
        wait_card(camera)
        file = assigned_file(camera, 1)
    assert file
    camera.wait_until(lambda: isinstance(saved_settings.saved(camera),dict),'SETTINGS.JSN saved on drained SD media',seconds=15)
    assert saved_settings.saved(camera)['recipes']['c1']==file
    saved=_read_json(camera, 'FUJIMOD/CSETTING/'+file)
    if not camera.menu_is_open() or not on_page(camera, 'recipes_setting_page'):
        camera.return_to_shooting()
        _open_saved_recipe(camera, guide, file)
    action(camera, guide, 'recipes_setting_edit')
    with guide.step('View the saved recipe'):
        camera.wait_until(lambda: on_page(camera, 'recipes_edit_page'), 'EDIT/CHECK open', seconds=10)
        choose_item(camera, 'recipes_edit_row_2')
        guide.report['saved_c1_recipe']=dict(file=file,document=saved)
        assert saved.get('film_simulation','Provia')
    camera.return_to_shooting()
    return file,saved


def _load_recipe(camera, guide):
    camera.return_to_shooting()
    file=assigned_file(camera, 1)
    open_root(camera, guide)
    action(camera, guide, 'recipes_root_unselect')
    camera.wait_until(lambda: status(camera)['current'] == -1, 'CURRENT cleared', seconds=10)
    camera.return_to_shooting()
    _open_saved_recipe(camera,guide,file)
    action(camera, guide, 'recipes_setting_select')
    wait_card(camera)
    camera.return_to_shooting()
    assert status(camera)['active']==1


def save_and_recall(camera, guide, index):
    """A different live film proves recall applies the newly saved cache."""
    film = catalog(camera).films[index]
    choose_film(camera, guide, index)
    file, saved = _save_recipe(camera, guide)
    choose_film(camera, guide, index + 1 if index + 1 < len(catalog(camera).films) else index - 1)
    assert selected_film(camera) != film.value
    _load_recipe(camera, guide)
    assert selected_film(camera) == film.value
    assert _read_json(camera, 'FUJIMOD/CSETTING/' + file) == saved
    return film


if built('recipes'):
    @card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
    @walkthrough('Create a custom setting in C1', start_from=ordinary_films_ready)
    def c1_ready(camera, guide):
        wait_loaded(camera, CARD_FILMS)
        wait_card(camera)
        camera.set_focus_mode('mf')
        # Preserve a different saved baseline so SAVE THE CHANGES is available
        # even when the selected film already matches the initial C1 film.
        item = _sharpness_row(camera)
        original = input_setting(camera, 'sharpness')
        with guide.step(t'Choose {item.path()}'):
            camera.select_menu_item(item)
        camera.open_menu_item(item)
        original_key = camera.menu()['selected_item']['value']
        with guide.step('Choose another sharpness value'):
            choose_row(camera, (original_key+1) % len(camera.menu()['raw_items']))
        camera.press('menu')
        camera.return_to_shooting()
        assert input_setting(camera, 'sharpness') != original
        _save_recipe(camera, guide)
        sharpness(camera, guide, original_key)
        assert input_setting(camera, 'sharpness') == original


    def _custom(first, card):
        kind = 'card' if card else 'built-in'

        @card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
        @walkthrough(f'Save {kind} film {first+1} to C1 and recall its settings', start_from=c1_ready)
        def recalled(camera, guide):
            wait_loaded(camera, CARD_FILMS)
            wait_card(camera)
            index = len(catalog(camera).builtins)+first if card else first
            film = save_and_recall(camera, guide, index)
            with guide.step(f'View C1 with {film.label} in shooting'):
                assert selected_film(camera) == film.value
                # A recalled stock film runs on stock's own curve, not the mod's recipe table.
                assert_recipe_applied(camera, expected_recipe(camera, index),
                                      explicit_recipe=film.value >= 14)

        @ordinary_still_inputs
        @walkthrough(f'Photograph the recalled C1 {kind} film {first+1}', start_from=recalled)
        def selected(camera, guide):
            index = len(catalog(camera).builtins)+first if card else first
            film = catalog(camera).films[index]
            photo_workflow(camera, guide, value=film.value, label=f'C1 with {film.label}',
                           expected_recipe=expected_recipe(camera, index))

        recalled.walkthrough_factory = selected.walkthrough_factory = True
        return recalled, selected


    for _card in (False, True):
        for _first in range(len(CARD_FILMS) if _card else len(target_builtins())):
            _suffix = f'{"card" if _card else "builtin"}_{_first+1:02}'
            globals()[f'recall_{_suffix}'], globals()[f'custom_{_suffix}'] = _custom(_first, _card)
