"""EDIT/SAVE CUSTOM SETTING root: sections, current row and library views."""
from emulator.viewer.menu_rows import row_statuses
from tools.walkthroughs.card_json import card_json
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.per_theme import for_stock_style
from tools.walkthroughs.heroes import scenario
from tools.walkthroughs.menu_rows import menu_row
from tools.walkthroughs.text_entry import accept, keyboard, shown_texts, type_text

from . import _xpp
from ._fixtures import WRITABLE_CARD, filename
from ._helpers import (action, saved_owner, assigned_file, at_shooting_menu, catalog, choose_item, choose_row,
                       current_file, favorite_title, library_files, mapping, menu_item_key, open_root,
                       saved_auto_update, saved_current, status, wait_card)


ROOT_ROW_TEXT = {
    'recipes_root_current': 'Recipe 01',
    'recipes_root_save_new': 'SAVE CURRENT AS NEW',
    'recipes_root_auto': 'AUTO-UPDATE CURRENT',
    'recipes_root_unselect': 'UNSELECT',
    'recipes_root_c1': 'Recipe 01',
    'recipes_root_c2': 'Recipe 02',
    'recipes_root_c3': 'Recipe 03',
    'recipes_root_c4': 'Kodachrome 64',
    'recipes_root_c5': 'Recipe 05',
    'recipes_root_c6': 'Recipe 06',
    'recipes_root_c7': 'Recipe 07',
    'recipes_root_mine': 'MY RECIPES',
    'recipes_root_by_name': 'BY NAME',
    'recipes_root_by_film': 'BY FILM SIMULATION',
    'recipes_root_by_author': 'BY AUTHOR',
    'recipes_root_any_color': 'ANY COLOR',
    'recipes_root_any_mono': 'ANY MONOCHROME',
    'recipes_root_uses_custom': 'USES CUSTOM FILM',
    'recipes_root_hidden': 'HIDDEN',
    'recipes_root_erase_hidden': 'ERASE HIDDEN',
    'recipes_root_control': 'SETTING CONTROL',
    'recipes_root_owner': 'ENTER AUTHOR INFO',
}


@card_files(WRITABLE_CARD)
@walkthrough('Edit/Save Custom Setting: every root row')
def root_rows(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    with guide.step('EDIT/SAVE CUSTOM SETTING: CURRENT and FAVORITES'):
        assert 'EDIT/SAVE CUSTOM SETTING' in shown_texts(camera, title=True)
        assert 'Recipe 01' in shown_texts(camera), shown_texts(camera)
        menu = camera.menu()
        statuses = row_statuses(menu)
        assert statuses[menu_item_key(camera, 'recipes_root_current_heading')] == 2  # heading
        assert statuses[menu_item_key(camera, 'recipes_root_favorites_heading')] == 2
        assert statuses[menu_item_key(camera, 'recipes_root_library_heading')] == 2
        assert statuses[menu_item_key(camera, 'recipes_root_current')] != 3
        assert statuses[menu_item_key(camera, 'recipes_root_c1')] != 3
    for name, label in ROOT_ROW_TEXT.items():
        with guide.step(t'Choose {ref(menu=name)}'):
            choose_item(camera, name)
        assert camera.menu()['selected_item']['value'] == menu_item_key(camera, name)
        assert label in shown_texts(camera), (name, shown_texts(camera))
    with guide.step('BACK returns to the shooting menu'):
        camera.press('back')
    camera.wait_until(lambda: at_shooting_menu(camera), 'root closed', seconds=15)


@card_files(WRITABLE_CARD)
@walkthrough('Edit/Save Custom Setting: CURRENT name, favorite badges and counts')
def root_values(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    with guide.step('CURRENT shows the loaded setting; C1-C7 show their names'):
        assert camera.menu()['selected_item']['value'] == menu_item_key(camera, 'recipes_root_current')
        assert 'Recipe 01' in shown_texts(camera), shown_texts(camera)
    assert current_file(camera) == filename(0)
    for slot in range(1, 8):
        assert assigned_file(camera, slot) == filename(slot - 1)
    with guide.step('BY NAME shows the library count'):
        choose_item(camera, 'recipes_root_by_name')
        assert camera.menu()['selected_item']['value'] == menu_item_key(camera, 'recipes_root_by_name')
        assert str(len(library_files(camera))) in shown_texts(camera), shown_texts(camera)


@card_files(WRITABLE_CARD)
@walkthrough('Unselect CURRENT leaves live settings unchanged')
def unselect(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    if _xpp.is_xpp(camera):
        return _unselect_xpp(camera, guide)
    open_root(camera, guide)
    before = bytes(camera.board.read_memory(camera.symbols['ui_input_settings'], 0x73c, 0))
    action(camera, guide, 'recipes_root_unselect')
    camera.wait_until(lambda: status(camera)['current'] == -1, 'CURRENT cleared', seconds=10)
    with guide.step('CURRENT is NONE; the live settings stay'):
        assert status(camera)['current'] == -1
        after = bytes(camera.board.read_memory(camera.symbols['ui_input_settings'], 0x73c, 0))
        assert after == before, [(hex(i), before[i], after[i]) for i in range(len(before)) if before[i] != after[i]]
        # CURRENT is disabled while nothing is loaded, so read its row in place.
        menu = camera.menu()
        key = menu_item_key(camera, 'recipes_root_current')
        index = next(i for i, row in enumerate(menu['raw_items']) if row['value'] == key)
        assert menu_row(camera, index)['label'] == 'NONE'


def _unselect_xpp(camera, guide):
    _xpp.open_root(camera, guide)
    assert _xpp.loaded(camera) is not None and 'Recipe 01' in _xpp.shown(camera), _xpp.shown(camera)
    before = _xpp.current_settings(camera)
    _xpp.unselect(camera, guide)
    with guide.step('CURRENT is NONE; the live settings stay'):
        assert 'Recipe 01' in _xpp.shown(camera), 'C1 keeps its setting'
        assert _xpp.current_settings(camera) == before
    camera.return_to_shooting()
    camera.wait_until(lambda: 'c1' in (saved := _xpp.saved_recipes(camera)) and 'current' not in saved,
                      'no CURRENT saved', seconds=15)


@card_files(WRITABLE_CARD)
@walkthrough('AUTO-UPDATE CURRENT toggles and persists')
def auto_update(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    with guide.step('AUTO-UPDATE CURRENT: OFF'):
        assert camera.word(camera.symbols['recipes_auto_update']) == 0
        choose_item(camera, 'recipes_root_auto')
        assert 'OFF' in shown_texts(camera), shown_texts(camera)
    camera.press('menu')
    camera.wait_until(lambda: camera.word(camera.symbols['recipes_auto_update']) == 1, 'auto-update on', seconds=10)
    with guide.step('AUTO-UPDATE CURRENT: ON'):
        assert 'ON' in shown_texts(camera), shown_texts(camera)
    camera.wait_until(lambda: saved_auto_update(camera) is True,
                      'AUTO-UPDATE saved', seconds=10)
    camera.press('menu')
    camera.wait_until(lambda: camera.word(camera.symbols['recipes_auto_update']) == 0, 'auto-update off', seconds=10)
    camera.wait_until(lambda: saved_auto_update(camera) is False,
                      'AUTO-UPDATE OFF saved', seconds=10)


@card_files(WRITABLE_CARD)
@walkthrough('Save Current as New into the library', role='hero', feature='recipes',
             hero=ref(menu=_xpp.hero_row('recipes_edit_save')))
def save_current_as_new(camera, guide):
    with scenario(guide, 'saved-recipe-is-current'):
        _save_current_as_new(camera, guide)


# MENU STYLE STOCK names it with stock's own keyboard (lib/text-entry stock_keyboard.c).
for_stock_style(save_current_as_new)


def _save_current_as_new(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    if _xpp.is_xpp(camera):
        return _save_current_as_new_xpp(camera, guide)
    before = {row['file'] for row in catalog(camera)}
    open_root(camera, guide)
    action(camera, guide, 'recipes_root_save_new')
    with guide.step('Choose LIBRARY'):
        choose_row(camera, 0)
    camera.press('menu')
    with guide.step('Name the new custom setting'):
        type_text(camera, 'X')
        assert keyboard(camera)['text'] == 'Recipe 01 REMIXX'
    accept(camera)
    wait_card(camera, count=8)
    with guide.step('The new setting is CURRENT'):
        index = next(i for i, row in enumerate(catalog(camera)) if row['name'] == 'Recipe 01 REMIXX')
        assert catalog(camera)[index]['folder'] == 0
        assert current_file(camera) == catalog(camera)[index]['file']
        filename = catalog(camera)[index]['file']
        assert filename not in before
        path = 'FUJIMOD/CSETTING/' + filename
        saved = card_json(camera.card_file(path))
        assert saved['name'] == 'Recipe 01 REMIXX', saved
        assert {row['file'] for row in catalog(camera)} == before | {filename}
    camera.return_to_shooting()
    camera.wait_until(lambda: saved_current(camera, filename), 'new CURRENT filename saved', seconds=15)
    with guide.step('The new library file and CURRENT are saved'):
        assert saved_current(camera, filename)
        assert card_json(camera.card_file(path)) == saved
        guide.report.setdefault('recipe_actions', []).append(dict(
            action='save_current_as_new', destination='library', path=path,
            current=filename, name=saved['name'], count=8))


def _save_current_as_new_xpp(camera, guide):
    before = _xpp.recipe_files(camera)
    _xpp.open_root(camera, guide)
    _xpp.choose(camera, guide, 'SAVE CURRENT AS NEW')
    camera.wait_until(lambda: 'LIBRARY' in _xpp.labels(camera), 'the destinations', seconds=10)
    _xpp.choose(camera, guide, 'LIBRARY')
    with guide.step('Name the new custom setting'):
        type_text(camera, 'X')
        name = keyboard(camera)['text']
        assert name == 'MY RECIPE 1X', name
    accept(camera)
    # The X-Processor Pro recipes UI writes the file once the menu has closed.
    with guide.step('Leave the menu to save it'):
        camera.return_to_shooting()
        wait_card(camera, count=8)
    camera.wait_until(lambda: _xpp.saved_recipes(camera).get('current') not in before | {None},
                      'new CURRENT filename saved', seconds=15)
    with guide.step('The new library file and CURRENT are saved'):
        current = _xpp.saved_recipes(camera)['current']
        path = 'FUJIMOD/CSETTING/' + current
        saved = json.loads(camera.card_file(path))
        assert saved['name'] == name, saved
        assert _xpp.recipe_files(camera) == before | {current}
        assert _xpp.loaded(camera) is not None
        guide.report.setdefault('recipe_actions', []).append(dict(
            action='save_current_as_new', destination='library', path=path,
            current=current, name=saved['name'], count=8))


@card_files(WRITABLE_CARD)
@walkthrough('CURRENT opens the current setting page')
def current_row(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    choose_item(camera, 'recipes_root_current', guide)
    camera.press('menu')
    camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'setting page drawn', seconds=10)
    with guide.step('The setting page opens for CURRENT'):
        assert shown_texts(camera, title=True) == [favorite_title(camera, 1, 'Recipe 01')], \
            shown_texts(camera, title=True)


@card_files(WRITABLE_CARD)
@walkthrough('ENTER AUTHOR INFO signs a remix with NAME and URL')
def author_info(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    action(camera, guide, 'recipes_root_owner')
    for row, text in ((0, 'Ansel'), (1, 'ansel.example')):
        with guide.step('Choose NAME' if row == 0 else 'Choose URL'):
            choose_row(camera, row)
        camera.press('menu')
        with guide.step('Type it'):
            assert keyboard(camera)['text'] == ''
            type_text(camera, text)
        accept(camera)
        with guide.step('The row shows it'):
            assert text in shown_texts(camera), shown_texts(camera)
    camera.wait_until(lambda: saved_owner(camera) == {'name': 'Ansel', 'url': 'ansel.example'},
                      'author info saved', seconds=20)
    camera.press('back')
    with guide.step('ENTER AUTHOR INFO shows the name'):
        assert 'Ansel' in shown_texts(camera), shown_texts(camera)
    action(camera, guide, 'recipes_root_save_new')
    with guide.step('Choose LIBRARY'):
        choose_row(camera, 0)
    camera.press('menu')
    with guide.step('The new setting starts as a remix of CURRENT'):
        assert keyboard(camera)['text'] == 'Recipe 01 REMIX'
    accept(camera)
    wait_card(camera, count=8)
    with guide.step('The remix is signed'):
        row = next(row for row in catalog(camera) if row['name'] == 'Recipe 01 REMIX')
        saved = card_json(camera.card_file('FUJIMOD/CSETTING/' + row['file']))
        assert (saved['author'], saved['remixed_by'], saved['remixed_by_url']) == \
            ('Walkthrough fixture', 'Ansel', 'ansel.example'), saved


# MENU STYLE STOCK names it with stock's own keyboard (lib/text-entry stock_keyboard.c).
for_stock_style(author_info)
