"""COPY and MOVE destination picker: LIBRARY and C1-C7."""
import json

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.per_theme import for_stock_style
from tools.walkthroughs.text_entry import drawn_texts, shown_texts

from ._fixtures import LIBRARY_CARD, WRITABLE_CARD, filename
from ._helpers import (action, assigned_file, back_to_root, catalog, choose_item, choose_list_row, choose_row,
                       confirm_replace, destinations_offered, mapping, on_page, open_favorite, open_library_file,
                       open_library_list, open_root, page_action, status, wait_card)


@card_files(WRITABLE_CARD)
@walkthrough('COPY to every destination')
def copy_destinations(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    open_favorite(camera, guide, 1)
    for slot in range(2, 8):
        page_action(camera, guide, 'recipes_setting_copy')
        with guide.step(f'Choose C{slot}'):
            choose_row(camera, slot)
        camera.press('menu')
        confirm_replace(camera, guide, slot)
        wait_card(camera)
        with guide.step(f'The copy replaced C{slot}'):
            assert assigned_file(camera, slot) != filename(0)
    page_action(camera, guide, 'recipes_setting_copy')
    with guide.step('Choose LIBRARY'):
        choose_row(camera, 0)
    camera.press('menu')
    wait_card(camera, count=14)
    # The X100T 1.11 redraws the menu a moment after the card write.
    camera.advance(500_000_000)
    with guide.step('The library holds the copies'):
        assert status(camera)['count'] == 14


for_stock_style(copy_destinations)


@card_files(LIBRARY_CARD)
@walkthrough('MOVE a library setting to a favorite and back')
def move_destinations(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=10)
    open_root(camera, guide)
    open_library_list(camera, guide)
    with guide.step('Open Recipe 08'):
        choose_list_row(camera, 0)
        camera.press('menu')
    page_action(camera, guide, 'recipes_setting_move_a')
    with guide.step('Choose C2'):
        assert destinations_offered(camera, range(1, 8)), camera.menu()['raw_items']
        choose_row(camera, 2)
    camera.press('menu')
    confirm_replace(camera, guide, 2)
    wait_card(camera)
    with guide.step('C2 now holds Recipe 08'):
        assert assigned_file(camera, 2) == filename(7)
        assert mapping(camera)['recipes']['c2'] == filename(7)


for_stock_style(move_destinations)


@card_files(LIBRARY_CARD)
@walkthrough('Read library names in STOCK menu style')
def stock_library_names(camera, guide):
    from tools.walkthroughs.menu_style import choose, reopen
    from tools.walkthroughs.text_entry import shown_texts

    wait_card(camera, count=10)
    # The menu starts in STOCK style without Focalized UI (X100T): choose it
    # only where another style is active.
    if camera.word('x70_menu_style_selected') != 0:
        choose(camera, guide, 0)
        reopen(camera, guide, 0, expect_save=False)
    open_root(camera, guide)
    open_library_list(camera, guide)
    with guide.step('Read Recipe 08, Recipe 09 and Recipe 10 in BY NAME'):
        labels = shown_texts(camera)
        for name in ('Recipe 08', 'Recipe 09', 'Recipe 10'):
            assert any(name in label for label in labels), (name, labels)


def _leave_edit_on_row(camera, guide, row):
    """EDIT/CHECK's cursor rests on value row `row`, then BACK to the setting."""
    page_action(camera, guide, 'recipes_setting_edit')
    # Pool rows carry no static caption to name in the step.
    with guide.step(f'Choose EDIT/CHECK row {row}'):
        choose_row(camera, row)
    camera.press('back')
    camera.wait_until(lambda: on_page(camera, 'recipes_setting_page'), 'setting page', seconds=10)


def _opened_on(camera, guide, description, key):
    """The page the pool just opened highlights row `key`, one of its rows."""
    with guide.step(description):
        menu = camera.menu()
        assert on_page(camera, 'recipes_picker_page'), menu['pointer']
        shown = [row['value'] for row in menu['raw_items']]
        assert menu['selected_item']['value'] == key, (menu['selected_item'], shown)
        assert key in shown, shown


# LIBRARY_CARD with C1 empty, so MOVE to C1 asks no REPLACE? question.
C1_EMPTY_CARD = {**LIBRARY_CARD, 'FUJIMOD/SETTINGS.JSN': json.dumps(
    {'recipes': {**{f'c{slot}': filename(slot - 1) for slot in range(2, 8)},
                 'current': filename(0), 'auto_update': False},
     'recipe_marks': {'hidden': ''}}).encode('ascii')}


@needs(ref(menu='menu_style_item'), 'STOCK')
@card_files(C1_EMPTY_CARD)
@walkthrough('COPY, MOVE and COMPARE WITH CURRENT open on a row they show after EDIT/CHECK')
def pool_opens_on_shown_row(camera, guide):
    from tools.walkthroughs.menu_style import choose, reopen

    camera.set_focus_mode('mf')
    wait_card(camera, count=10)
    choose(camera, guide, 0)
    reopen(camera, guide, 0, expect_save=False)
    open_root(camera, guide)
    open_library_file(camera, guide, filename(7))
    _leave_edit_on_row(camera, guide, 15)
    page_action(camera, guide, 'recipes_setting_copy')
    _opened_on(camera, guide, 'COPY opens on LIBRARY', 0)
    camera.press('menu')
    wait_card(camera, count=11)
    with guide.step('OK copied Recipe 08 to the library'):
        assert status(camera)['count'] == 11

    back_to_root(camera)
    open_library_file(camera, guide, filename(7))
    _leave_edit_on_row(camera, guide, 15)
    page_action(camera, guide, 'recipes_setting_move_a')
    _opened_on(camera, guide, 'MOVE opens on C1', 1)
    camera.press('menu')
    wait_card(camera)
    with guide.step('OK moved Recipe 08 to C1'):
        assert assigned_file(camera, 1) == filename(7)

    back_to_root(camera)
    open_favorite(camera, guide, 1)
    _leave_edit_on_row(camera, guide, 15)
    page_action(camera, guide, 'recipes_setting_compare')
    with guide.step('Recipe 08 differs from the current settings'):
        assert 'SAVE ALL' in shown_texts(camera), shown_texts(camera)
    _opened_on(camera, guide, 'COMPARE WITH CURRENT opens on SAVE ALL', 0)
    camera.press('menu')
    wait_card(camera)
    camera.wait_until(lambda: 'SAVE ALL' not in shown_texts(camera), 'SAVE ALL saved', seconds=5)
    camera.return_to_shooting()
