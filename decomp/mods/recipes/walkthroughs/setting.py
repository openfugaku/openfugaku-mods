"""Setting page: SELECT, MOVE, EDIT/CHECK, SAVE/RESET, COPY, PROTECT, ERASE, RENAME."""
from emulator.viewer.menu_rows import row_statuses
from tools.walkthroughs.card_json import card_json
from fujimod.walkthroughs import ref, walkthrough
from tools.focalized_ui.drawn_text import drawn_text_boxes
from tools.walkthroughs.applicability import needs_capability, needs_linked
from tools.walkthroughs.display import observe_display
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.per_theme import for_stock_style
from tools.walkthroughs.heroes import scenario
from tools.walkthroughs.stock_settings import offset
from tools.walkthroughs.menu_rows import menu_row
from tools.walkthroughs.text_entry import (LETTERS, SHIFT_LOCKED, SHIFT_OFF, TEXT_END, TEXT_START, accept,
                                           focus_key, hint_shown, hold_key, keyboard, lift, press_key,
                                           shown_texts, slide_space, tap_text, type_text)

from . import _xpp
from .places import focalized_open
from ._fixtures import LIBRARY_CARD, PROTECTED_CARD, WRITABLE_CARD, filename
from ._helpers import (action, asks, page_action, assigned_file, catalog, choose_item, choose_list_row, choose_row, current_file,
                       favorite_title, library_files,
                       mapping, menu_item_key, open_favorite, open_library_list, open_root,
                       saved_current, status, wait_card, wait_setting_left, auto_presets)


SETTING_ROW_TEXT = {
    'recipes_setting_select': 'SELECT AS CURRENT',
    'recipes_setting_move_a': 'MOVE TO LIBRARY',
    'recipes_setting_move_b': 'MOVE TO HIDDEN',
    'recipes_setting_edit': 'EDIT/CHECK',
    'recipes_setting_compare': 'COMPARE WITH CURRENT',
    'recipes_setting_copy': 'COPY',
    'recipes_setting_protect': 'PROTECT',
    'recipes_setting_erase': 'ERASE',
    'recipes_setting_rename': 'EDIT CUSTOM NAME',
}


@card_files(WRITABLE_CARD)
@walkthrough('Setting page: every row')
def setting_rows(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    open_favorite(camera, guide, 2)
    with guide.step('A favorite setting page'):
        assert any('Recipe 02' in text for text in shown_texts(camera, title=True)), \
            shown_texts(camera, title=True)
    menu = camera.menu()
    statuses = row_statuses(menu)
    with guide.step('Focalized UI names the author above the rows; stock menus do not'):
        author = statuses.get(menu_item_key(camera, 'recipes_setting_author'), 3)
        assert author == (2 if focalized_open(camera) else 3), (author, statuses)
    for name in ('recipes_setting_select', 'recipes_setting_move_a', 'recipes_setting_move_b',
                 'recipes_setting_edit', 'recipes_setting_compare', 'recipes_setting_copy',
                 'recipes_setting_protect', 'recipes_setting_erase', 'recipes_setting_rename'):
        assert statuses[menu_item_key(camera, name)] != 3, name
    assert statuses.get(menu_item_key(camera, 'recipes_setting_save_changes'), 3) == 3
    assert statuses.get(menu_item_key(camera, 'recipes_setting_reset_changes'), 3) == 3
    for name, label in SETTING_ROW_TEXT.items():
        with guide.step(t'Choose {ref(menu=name)}'):
            choose_item(camera, name)
        assert camera.menu()['selected_item']['value'] == menu_item_key(camera, name)
        assert label in shown_texts(camera), (name, shown_texts(camera))


@card_files(LIBRARY_CARD)
@walkthrough('SELECT AS CURRENT applies a library setting', role='hero', feature='recipes',
             hero=ref(menu=_xpp.hero_row('recipes_setting_page')))
def select_current(camera, guide):
    with scenario(guide, 'selected-recipe-is-current-and-applied'):
        _select_current(camera, guide)


def _select_current(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=10)
    if _xpp.is_xpp(camera):
        return _select_current_xpp(camera, guide)
    open_root(camera, guide)
    open_library_list(camera, guide)
    with guide.step('Open Recipe 09'):
        choose_list_row(camera, 1)
        camera.press('menu')
    page_action(camera, guide, 'recipes_setting_select')
    # CURRENT, Recipe 01, differs from the live settings at boot in AUTO ISO 2
    # MAX. A body with one AUTO ISO preset has no such difference to review.
    reviewed = auto_presets(camera) > 1
    if reviewed:
        _discard(camera, guide)
    else:
        assert 'Save Changes To Recipe 01?' not in shown_texts(camera), shown_texts(camera)
    wait_card(camera)
    with guide.step('Recipe 09 is CURRENT and the live film is Velvia'):
        if reviewed:
            assert camera.word(camera.symbols['recipes_leave_result']) == 1
        assert current_file(camera) == filename(8)
        assert camera.word(camera.symbols['ui_input_settings'] + offset(camera, 'fsim')) == 3
    _select_current_saved(camera, guide)


def _discard(camera, guide):
    with guide.step('Choose Discard'):
        assert 'Save Changes To Recipe 01?' in shown_texts(camera), shown_texts(camera)
        if focalized_open(camera):
            screen = observe_display(camera, 'lcd')
            assert screen is not None
            texts = dict(drawn_text_boxes(camera.board, camera.symbols, text_bounds=True))
            assert {'AUTO ISO 2 MAX', '1600'} <= texts.keys(), texts
            for label in ('Save', 'Discard'):
                assert label in texts, texts
                left, top, right, bottom = texts[label]
                assert 0 <= left < right <= screen.width and 0 <= top < bottom <= screen.height, texts
            camera.press('down')
        else:
            camera.press('right')
    camera.press('menu')


def _select_current_saved(camera, guide):
    camera.return_to_shooting()
    camera.wait_until(lambda: saved_current(camera, filename(8)), 'selected CURRENT filename saved', seconds=15)
    with guide.step('Recipe 09 remains saved and selected'):
        path = 'FUJIMOD/CSETTING/' + filename(8)
        saved = card_json(camera.card_file(path))
        assert saved['name'] == 'Recipe 09' and saved['film_simulation'] == 'Velvia', saved
        assert saved_current(camera, filename(8))
        assert current_file(camera) == filename(8)
        assert camera.word(camera.symbols['ui_input_settings'] + offset(camera, 'fsim')) == 3
        guide.report.setdefault('recipe_actions', []).append(dict(
            action='select_current', path=path, current=filename(8),
            name=saved['name'], film='Velvia', stock_film=3))


def _select_current_xpp(camera, guide):
    _xpp.open_root(camera, guide)
    _xpp.choose(camera, guide, 'BY NAME')
    camera.wait_until(lambda: 'Recipe 09' in _xpp.labels(camera), 'the library list', seconds=10)
    _xpp.choose(camera, guide, 'Recipe 09')
    camera.wait_until(lambda: 'SELECT AS CURRENT' in _xpp.labels(camera), 'the setting page', seconds=10)
    _xpp.choose(camera, guide, 'SELECT AS CURRENT')
    wait_card(camera)
    camera.return_to_shooting()
    camera.wait_until(lambda: _xpp.saved_recipes(camera).get('current') == filename(8),
                      'selected CURRENT filename saved', seconds=15)
    with guide.step('Recipe 09 is CURRENT and the live film is Velvia'):
        path = 'FUJIMOD/CSETTING/' + filename(8)
        saved = json.loads(camera.card_file(path))
        assert saved['name'] == 'Recipe 09' and saved['film_simulation'] == 'Velvia', saved
        assert _xpp.stored_films(camera) == {3}, _xpp.stored_films(camera)
        guide.report.setdefault('recipe_actions', []).append(dict(
            action='select_current', path=path, current=filename(8),
            name=saved['name'], film='Velvia', stock_film=3))


@card_files(WRITABLE_CARD)
@walkthrough('COPY a favorite to the library')
def copy_to_library(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    open_favorite(camera, guide, 1)
    action(camera, guide, 'recipes_setting_copy')
    with guide.step('Choose LIBRARY'):
        choose_row(camera, 0)
    camera.press('menu')
    wait_card(camera, count=8)
    with guide.step('The copy is in the library as Recipe 01 REMIX'):
        assert status(camera)['count'] == 8, status(camera)
        assert any(row['name'] == 'Recipe 01 REMIX' for row in library_files(camera)), library_files(camera)


@card_files(PROTECTED_CARD)
@walkthrough('PROTECT grays out the write actions with the key value; UNPROTECT restores them')
def protect(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    open_favorite(camera, guide, 2)
    protected = next(row for row in catalog(camera) if row['file'] == filename(1))
    with guide.step('Recipe 02 is protected'):
        assert protected['protected'] == 1
    menu = camera.menu()
    statuses = row_statuses(menu)
    for name in ('recipes_setting_edit', 'recipes_setting_erase', 'recipes_setting_rename'):
        assert statuses[menu_item_key(camera, name)] == 2, name
    with guide.step('UNPROTECT is offered'):
        choose_item(camera, 'recipes_setting_protect')
        assert 'UNPROTECT' in shown_texts(camera), shown_texts(camera)
    with guide.step('Choose UNPROTECT'):
        camera.press('menu')
    wait_card(camera)
    with guide.step('Recipe 02 is writable again'):
        assert next(row for row in catalog(camera)
                    if row['file'] == filename(1))['protected'] == 0


@card_files(WRITABLE_CARD)
@walkthrough('EDIT CUSTOM NAME renames a setting')
def rename(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    open_favorite(camera, guide, 1)
    action(camera, guide, 'recipes_setting_rename')
    with guide.step('Edit the name'):
        assert keyboard(camera)['text'] == 'Recipe 01'
        type_text(camera, 'X')
    accept(camera)
    wait_card(camera)
    with guide.step('The setting and its page title show its new name'):
        assert any(row['name'] == 'Recipe 01X' for row in catalog(camera))
        camera.wait_until(lambda: shown_texts(camera, title=True) == [favorite_title(camera, 1, 'Recipe 01X')],
                          'page title renamed', seconds=10)


# MENU STYLE STOCK names it with stock's own keyboard (lib/text-entry stock_keyboard.c).
for_stock_style(rename)


def _delete(key):
    return key['kind'] == 'delete'


def _shift(key):
    return key['kind'] == 'shift'


def _caret_left(key):
    return key['kind'] == 'caret_left'


def _caret_right(key):
    return key['kind'] == 'caret_right'


def _edit_name(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    open_favorite(camera, guide, 1)
    action(camera, guide, 'recipes_setting_rename')


def _assert_named(camera, guide, name):
    wait_card(camera)
    with guide.step('The setting shows the typed name'):
        assert any(row['name'] == name for row in catalog(camera)), (name, catalog(camera))


# FujiMod's own keyboard, which Focalized UI presents; a body without it types
# on the stock grid, which has no shift, layers or long press. The buttons
# reach every key and every long press, on a body with or without a touch panel.
@needs_linked('Focalized_observedMenuTree')
@card_files(WRITABLE_CARD)
@walkthrough('The name keyboard with the buttons: delete, shift, caps lock, layers, Q, the dial and the caret')
def name_keyboard(camera, guide):
    _edit_name(camera, guide)
    with guide.step('Q on delete erases a word'):
        focus_key(camera, _delete)
        assert 'DELETE WORD' in hint_shown(camera), hint_shown(camera)
        camera.press('q', navigation=True, capture=False)
        assert keyboard(camera)['text'] == 'Recipe ', keyboard(camera)
    with guide.step('Delete erases a character'):
        press_key(camera, _delete)
        assert keyboard(camera)['text'] == 'Recipe', keyboard(camera)
    with guide.step('Shift types one capital'):
        type_text(camera, ' C')
        assert keyboard(camera)['shift'] == SHIFT_OFF
    with guide.step('Shift twice locks capitals'):
        press_key(camera, _shift)
        press_key(camera, _shift)
        assert keyboard(camera)['shift'] == SHIFT_LOCKED
    with guide.step('Caps lock stays on'):
        type_text(camera, 'AB')
        assert keyboard(camera)['shift'] == SHIFT_LOCKED
        press_key(camera, _shift)
        assert keyboard(camera)['shift'] == SHIFT_OFF
    with guide.step('The number and symbol layers'):
        type_text(camera, 'x1#')
    with guide.step('Q offers the focused key\'s choices'):
        press_key(camera, lambda key: key['kind'] == 'layer' and key['layer'] == LETTERS)
        focus_key(camera, lambda key: key['character'] == 'a')
        assert {'Q', 'a  A'} <= set(hint_shown(camera)), hint_shown(camera)
        camera.press('q', navigation=True, capture=False)
        assert keyboard(camera)['alternatives'] == 'aA', keyboard(camera)
    with guide.step('The D-pad chooses and OK types it'):
        camera.press('right', navigation=True, capture=False)
        camera.press('ok', navigation=True, capture=False)
        assert keyboard(camera)['text'] == 'Recipe CABx1#A', keyboard(camera)
    with guide.step('Q on a caret key takes the caret to the start'):
        focus_key(camera, _caret_left)
        assert 'TO START' in hint_shown(camera), hint_shown(camera)
        camera.press('q', navigation=True, capture=False)
        assert keyboard(camera)['cursor'] == 0, keyboard(camera)
    with guide.step('Typing inserts at the caret'):
        type_text(camera, 'My ')
        assert keyboard(camera)['text'] == 'My Recipe CABx1#A', keyboard(camera)
    with guide.step('The caret keys move the caret'):
        press_key(camera, _caret_left)
        assert keyboard(camera)['cursor'] == 2, keyboard(camera)
        press_key(camera, _caret_right)
        press_key(camera, _caret_right)
        assert keyboard(camera)['cursor'] == 4, keyboard(camera)
    with guide.step('The dial moves the caret'):
        camera.dial(-1)
        assert keyboard(camera)['cursor'] == 3, keyboard(camera)
        camera.dial(1)
        camera.dial(-1)
        assert keyboard(camera)['cursor'] == 3, keyboard(camera)
    with guide.step('The delete button deletes before the caret'):
        camera.tap_control('delete_button', navigation=True)
        assert keyboard(camera)['text'] == 'MyRecipe CABx1#A', keyboard(camera)
        type_text(camera, '-')
        assert keyboard(camera)['text'] == 'My-Recipe CABx1#A', keyboard(camera)
    accept(camera)
    _assert_named(camera, guide, 'My-Recipe CABx1#A')


@needs_capability('touchscreen')
@needs_linked('Focalized_observedMenuTree')
@card_files(WRITABLE_CARD)
@walkthrough('The name keyboard by touch: typing, long press, sliding to a choice and the caret')
def name_keyboard_touch(camera, guide):
    _edit_name(camera, guide)
    with guide.step('Holding delete erases a word'):
        lift(camera, hold_key(camera, _delete))
        assert keyboard(camera)['text'] == 'Recipe ', keyboard(camera)
    with guide.step('Typing by touch'):
        type_text(camera, 'q.', touch=True)
    with guide.step('Holding a key offers its choices'):
        press_key(camera, lambda key: key['kind'] == 'layer' and key['layer'] == LETTERS, touch=True)
        finger = hold_key(camera, lambda key: key['character'] == 'e')
        assert keyboard(camera)['alternatives'] == 'eE3', keyboard(camera)
    with guide.step('Sliding to a choice types it'):
        lift(camera, finger, choice='3')
        assert keyboard(camera)['text'] == 'Recipe q.3', keyboard(camera)
    with guide.step('Touching the text puts the caret there'):
        tap_text(camera, TEXT_START)
        assert keyboard(camera)['cursor'] == 0, keyboard(camera)
    with guide.step('Typing inserts at the caret'):
        type_text(camera, 'My ', touch=True)
        assert keyboard(camera)['text'] == 'My Recipe q.3', keyboard(camera)
    with guide.step('A caret key moves the caret'):
        press_key(camera, _caret_left, touch=True)
        assert keyboard(camera)['cursor'] == 2, keyboard(camera)
    with guide.step('Holding space slides the caret like a trackpad'):
        before = keyboard(camera)['cursor']
        slide_space(camera, 64)
        assert keyboard(camera)['cursor'] > before, (before, keyboard(camera))
    with guide.step('Touching past the text puts the caret at its end'):
        tap_text(camera, TEXT_END)
        state = keyboard(camera)
        assert state['cursor'] == len(state['text']), state
    accept(camera, touch=True)
    _assert_named(camera, guide, 'My Recipe q.3')


@card_files(LIBRARY_CARD)
@walkthrough('ERASE a library setting')
def erase(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=10)
    open_root(camera, guide)
    open_library_list(camera, guide)
    with guide.step('Open Recipe 10'):
        choose_list_row(camera, 2)
        camera.press('menu')
    page_action(camera, guide, 'recipes_setting_erase')
    with guide.step('ERASE? asks first'):
        assert asks(camera, 'ERASE?', 'Recipe 10'), shown_texts(camera)
    with guide.step('Choose OK'):
        camera.press('up')
        camera.press('menu')
    wait_card(camera, count=9)
    wait_setting_left(camera)
    with guide.step('Recipe 10 is gone, back in its list'):
        assert not any(row['name'] == 'Recipe 10' for row in catalog(camera))
        assert any(text.startswith('Recipe ') for text in shown_texts(camera)), shown_texts(camera)
        assert 'Recipe 10' not in shown_texts(camera), shown_texts(camera)
