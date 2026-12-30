"""Favorites, library views, hidden settings and MOVE."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.per_theme import for_stock_style
from tools.walkthroughs.text_entry import accept, keyboard, shown_texts, type_text

from ._fixtures import LIBRARY_CARD, SPARSE_FAVORITES, WRITABLE_CARD, filename
from ._helpers import (action, page_action, assigned_file, at_shooting_menu, back_to_root, catalog, choose_item,
                       choose_list_row, choose_row, confirm_replace, destinations_offered, favorite_title,
                       mapping,
                       menu_item_key, open_favorite, open_library_list, open_root, status, wait_card)


# LIBRARY_CARD pins files 0-6 to C1-C7; its library is files 7, 8 and 9:
# one Provia, Velvia and Astia setting, in film-group rank order.
FILM_GROUPS = (('Provia', 'Recipe 08'), ('Velvia', 'Recipe 09'), ('Astia', 'Recipe 10'))
# Authors in order, the settings without one last.
AUTHOR_GROUPS = (('Second fixture', 'Recipe 08'), ('Walkthrough fixture', 'Recipe 10'), ('OTHER', 'Recipe 09'))


def focalized_open(camera):
    gl = getattr(camera, 'focalized_ui_menu', None)
    return gl is not None and gl.open(camera.board)


def assert_files_page(camera, title):
    """The library list titled `title` owns the screen, whether Focalized UI
    or stock draws it.

    Focalized UI publishes the hosted root page's node (and marks the screen
    full_page); stock reports the list page's own node."""
    menu = camera.menu()
    if focalized_open(camera):
        assert menu.get('screen_kind') == 'full_page', menu
    else:
        assert menu['pointer'] == camera._nodes()[camera.symbols['recipes_files_page']], menu
    assert shown_texts(camera, title=True) == [title], shown_texts(camera, title=True)


@card_files(SPARSE_FAVORITES)
@walkthrough('Favorites: filled and empty C slots')
def favorites(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    with guide.step('C1 is filled; C2-C7 offer CREATE NEW'):
        assert 'Recipe 01' in shown_texts(camera), shown_texts(camera)
    for slot in range(2, 8):
        with guide.step(f'Choose C{slot} CREATE NEW'):
            choose_item(camera, f'recipes_root_c{slot}')
            assert 'CREATE NEW' in shown_texts(camera), shown_texts(camera)
    open_favorite(camera, guide, 1)
    with guide.step('C1 opens its setting page'):
        assert shown_texts(camera, title=True) == [favorite_title(camera, 1, 'Recipe 01')], \
            shown_texts(camera, title=True)
    camera.press('back')
    camera.press('back')
    camera.wait_until(lambda: at_shooting_menu(camera), 'root left', seconds=10)


@card_files(SPARSE_FAVORITES)
@walkthrough('CREATE NEW fills an empty favorite')
def create_new(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    open_root(camera, guide)
    item = choose_item(camera, 'recipes_root_c2', guide)
    camera.press('menu')
    with guide.step('Name the new C2 setting'):
        assert keyboard(camera)['text'] == 'Recipe 01 REMIX'
        type_text(camera, 'X')
    accept(camera)
    wait_card(camera, count=8)
    with guide.step('C2 holds the new setting'):
        assert assigned_file(camera, 2) != ''
        index = next(i for i, row in enumerate(catalog(camera)) if row['name'] == 'Recipe 01 REMIXX')
        assert assigned_file(camera, 2) == catalog(camera)[index]['file']
        camera.wait_until(lambda: 'Recipe 01 REMIXX' in shown_texts(camera), 'C2 shows the new name', seconds=3)


# MENU STYLE STOCK names it with stock's own keyboard (lib/text-entry stock_keyboard.c).
for_stock_style(create_new)


@card_files(LIBRARY_CARD)
@walkthrough('Library views: MY RECIPES, BY NAME, BY FILM SIMULATION, BY AUTHOR, ANY COLOR, ANY MONOCHROME, USES CUSTOM FILM, HIDDEN')
def library_views(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=10)
    open_root(camera, guide)
    # The views list library settings only. LIBRARY_CARD's library has no
    # monochrome or custom film and nothing hidden: those views open empty.
    # A list opens on its first row, by name.
    for name, title, member in (('recipes_root_mine', 'MY RECIPES', 'Recipe 08'),
                                ('recipes_root_by_name', 'BY NAME', 'Recipe 08'),
                                ('recipes_root_any_color', 'ANY COLOR', 'Recipe 08'),
                                ('recipes_root_any_mono', 'ANY MONOCHROME', None),
                                ('recipes_root_uses_custom', 'USES CUSTOM FILM', None),
                                ('recipes_root_hidden', 'HIDDEN', None)):
        choose_item(camera, name, guide)
        camera.press('menu')
        with guide.step(f'{title} lists its settings' if member else f'{title} opens empty'):
            assert_files_page(camera, title)
            if member:
                assert member in shown_texts(camera), (member, shown_texts(camera))
            else:
                shown = shown_texts(camera)
                assert shown[:2] == [title, 'NONE'] and not any(t.startswith('Recipe') for t in shown), shown
        camera.press('back')
    for item, title, kind, groups in (('recipes_root_by_film', 'BY FILM SIMULATION', 'film', FILM_GROUPS),
                                      ('recipes_root_by_author', 'BY AUTHOR', 'author', AUTHOR_GROUPS)):
        with guide.step(f'{title} lists {kind} groups'):
            choose_item(camera, item)
            assert camera.menu()['selected_item']['value'] == menu_item_key(camera, item)
            camera.press('menu')
            assert_files_page(camera, title)
            for position, (name, _) in enumerate(groups):
                choose_list_row(camera, position)
                assert name in shown_texts(camera), (position, name, shown_texts(camera))
        for position, (name, member) in enumerate(groups):
            with guide.step(f'{name} opens its settings'):
                choose_list_row(camera, position)
                camera.press('menu')
                assert_files_page(camera, name)
                assert member in shown_texts(camera), (member, shown_texts(camera))
                camera.press('back')
        with guide.step(f'BACK returns from {title}'):
            camera.press('back')


@card_files(LIBRARY_CARD)
@walkthrough('HIDDEN lists hidden settings and ERASE HIDDEN erases them')
def hidden(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=10)
    # Hide Recipe 08, the first library setting by name, through its page.
    open_root(camera, guide)
    open_library_list(camera, guide)
    with guide.step('Open Recipe 08'):
        choose_list_row(camera, 0)
        camera.press('menu')
    page_action(camera, guide, 'recipes_setting_move_b')
    wait_card(camera)
    back_to_root(camera)
    action(camera, guide, 'recipes_root_hidden')
    with guide.step('HIDDEN shows Recipe 08'):
        assert 'Recipe 08' in shown_texts(camera), shown_texts(camera)
    camera.press('back')
    action(camera, guide, 'recipes_root_erase_hidden')
    with guide.step('ERASE HIDDEN asks once'):
        assert 'ERASE HIDDEN?' in shown_texts(camera), shown_texts(camera)
    with guide.step('Choose OK'):
        camera.press('up')
        camera.press('menu')
    wait_card(camera, count=9)
    with guide.step('Hidden settings are erased'):
        assert not any(row['name'] == 'Recipe 08' for row in catalog(camera))
        assert mapping(camera).get('recipe_marks', {}).get('hidden', '') == ''


@card_files(LIBRARY_CARD)
@walkthrough('MOVE a library setting to a favorite and back to the library')
def move(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=10)
    open_root(camera, guide)
    open_library_list(camera, guide)
    with guide.step('Open Recipe 08'):
        choose_list_row(camera, 0)
        camera.press('menu')
    page_action(camera, guide, 'recipes_setting_move_a')
    with guide.step('MOVE TO FAVORITES offers the C slots'):
        assert destinations_offered(camera, range(1, 8)), camera.menu()['raw_items']
    with guide.step('Choose C3'):
        choose_row(camera, 3)
    camera.press('menu')
    confirm_replace(camera, guide, 3)
    wait_card(camera)
    with guide.step('Recipe 08 is C3'):
        assert assigned_file(camera, 3) == filename(7)
        assert mapping(camera)['recipes']['c3'] == filename(7)
    back_to_root(camera)
    open_favorite(camera, guide, 3)
    page_action(camera, guide, 'recipes_setting_move_a')
    wait_card(camera)
    with guide.step('Recipe 08 is back in the library'):
        assert assigned_file(camera, 3) == ''
