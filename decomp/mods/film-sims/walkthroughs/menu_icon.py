"""Native parent-row icons, with picker names retained for selection."""
from tools.walkthroughs.card_json import card_json
from tools.walkthroughs.target import built
import json
from PIL import Image
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import SETTINGS, card_files
from tools.walkthroughs.films.catalog import CARD_FILES, catalog, target_builtins
from tools.walkthroughs.films.choices import choose_film, drawn_labels, film_setting
from tools.walkthroughs.films.icons import expected_icons, film_slug, record_icon, screenshot
from tools.walkthroughs.films.selection import selected_film, picker
from .live_view import _objects, OPTIONAL_FILES
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.films.catalog import CARD_LOADER
from .prepared import CARD_FILMS, films_ready

# These checks read stock's drawn menu objects; Focalized UI, where built, is the
# default menu style and draws its own.
STOCK_MENU = {SETTINGS: b'{"menu":{"style":"stock"}}\n'}


def assert_menu_icon(camera, guide, value, label, icon):
    with guide.step(f'View {label} in the shooting menu'):
        camera.select_menu_item(film_setting(camera))
        assert camera.menu()['pointer'] == camera.symbols['ui_shooting_menu_node']
        assert selected_film(camera) == value
    key = picker(camera)['keys'][picker(camera)['values'].index(value)]
    assert record_icon(camera, key, word=0) == icon
    objects = list(_objects(camera))
    boxes = [box for resource, kind, box in objects
             if resource == icon and kind != 1 and box[0] >= 400]
    assert boxes, (label, 'parent value icon missing', hex(icon), objects)
    assert all(obj['text'].strip() != label for obj in drawn_labels(camera)), \
        (label, 'parent value still shows the film name')
    with Image.open(screenshot(camera, guide)) as frame:
        # Menu objects use a 640-unit width; screenshots stretch it to the frame.
        scale = frame.width / 640
        ink = max(sum(1 for pixel in frame.convert('RGB').crop(
                          (round(box[0] * scale), box[1], round(box[2] * scale), box[3])).getdata()
                      if min(pixel) < 80) for box in boxes)
    assert ink >= 20, (label, 'parent value icon has no visible ink', boxes, ink)
    guide.report.setdefault('menu_film_icons', []).append(dict(
        value=value, label=label, resource=icon, boxes=boxes, ink=ink,
        screenshot=guide.report['steps'][-1]['screenshot']))


def view_menu_icons(camera, guide, select):
    # Commit every stock, built-in and generic card option through native input.
    choose_film(camera, guide, 1)
    films = catalog(camera).films
    for index, film in enumerate(films):
        if not select(film):
            continue
        choose_film(camera, guide, index)
        assert_menu_icon(camera, guide, film.value, film.label,
                         expected_icons(camera, film_slug(film))[0])


@card_files({**CARD_FILES, **STOCK_MENU})
@walkthrough('View every stock film icon in the shooting menu', start_from=films_ready)
def menu_icons(camera, guide):
    view_menu_icons(camera, guide, lambda film: film.value < 14)


def _added_menu_icon(film):
    @card_files({**CARD_FILES, **STOCK_MENU})
    @walkthrough(f'View {film.label} in the shooting menu', start_from=films_ready)
    def display(camera, guide):
        view_menu_icons(camera, guide, lambda candidate: candidate.value == film.value)
    display.walkthrough_factory = True
    return display


# Each guide commits and checks one film through native input. Keeping the
# cases independent bounds CPU cost as the catalog grows without dropping any
# option or increasing the walkthrough time limit.
for _film in target_builtins():
    if 14 <= _film.value < 200:   # film-sims' added names
        globals()['added_menu_icon_' + _film.slug.replace('-', '_')] = _added_menu_icon(_film)


if CARD_FILMS:
    @needs_linked(CARD_LOADER)
    @card_files({**CARD_FILES, **STOCK_MENU})
    @walkthrough('View every card film icon in the shooting menu', start_from=films_ready)
    def card_menu_icons(camera, guide):
        view_menu_icons(camera, guide, lambda film: film.value >= 200)


def choose_optional(camera, guide, value, label):
    native = picker(camera)
    key = native['keys'][native['values'].index(value)]
    camera.return_to_shooting()
    with guide.step('Choose FILM SIMULATION'):
        camera.select_menu_item(film_setting(camera))
    camera.open_menu_item(film_setting(camera))
    with guide.step(f'Choose {label}'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == key, 64)
        # The icon-only parent must not erase the native picker name.
        assert any(obj['text'].strip() == label for obj in drawn_labels(camera)), label
    camera.press('menu')
    camera.return_to_shooting()


if CARD_FILMS:
    @card_files({**OPTIONAL_FILES, **STOCK_MENU})
    @walkthrough('View the shipped Leica X menu icon')
    def optional_menu_icons(camera, guide):
        from tools.walkthroughs.films.observe import wait_loaded
        wait_loaded(camera, (213,))
        film = card_json(OPTIONAL_FILES['FUJIMOD/FILMS/213LEICA.JSN'])
        choose_optional(camera, guide, 213, film['name'])
        assert_menu_icon(camera, guide, 213, film['name'], expected_icons(camera, film.get('icon', 'custom'))[0])


RECIPE_CASES = (
    ('MNUPROV.JSN', 'Provia', 0, 'PROVIA / STANDARD', 'provia'),
    ('MNUNEG.JSN', 'Classic Negative', 15, 'CLASSIC Neg.', 'classic-neg'),
    ('LEICAX.JSN', None, 213, 'LEICA X', 'leica-x'),
)
RECIPE_FILES = {**OPTIONAL_FILES, **{
    'FUJIMOD/RECIPES/' + file: json.dumps(dict(
        schema_version=2, name='Menu ' + slug, film_simulation=film)).encode('ascii')
    for file, film, _, _, slug in RECIPE_CASES if film is not None}}


def view_recipe_icons(camera, guide, cases):
    from tools.walkthroughs.films.observe import wait_loaded
    from decomp.mods.recipes.walkthroughs._helpers import (catalog, choose_item, current_file,
                                                           library_item, open_library_list,
                                                           open_root, status, wait_card)
    wait_loaded(camera, (213,))
    wait_card(camera, count=len(RECIPE_CASES))
    rows = catalog(camera)
    for file, _, value, label, slug in cases:
        open_root(camera, guide)
        open_library_list(camera, guide)
        item = library_item(camera, file)
        camera.select_menu_item(item)
        camera.open_menu_item(item)
        index = next(i for i, row in enumerate(rows) if row['file'] == file)
        assert rows[index]['film'] == value, rows[index]
        if status(camera)['busy']:
            camera.wait_until(lambda: not status(camera)['busy'], 'recipe decoded', seconds=10)
        choose_item(camera, 'recipes_setting_select')
        camera.press('menu')
        camera.wait_until(lambda: current_file(camera) == file, 'recipe selected', seconds=10)
        assert current_file(camera) == file, (status(camera), current_file(camera), file)
        camera.return_to_shooting()
        assert_menu_icon(camera, guide, value, label, expected_icons(camera, slug)[0])


if built('recipes'):
    @card_files({**RECIPE_FILES, **STOCK_MENU})
    @walkthrough('View menu icons after loading recipes for built-in films')
    def recipe_menu_icons(camera, guide):
        view_recipe_icons(camera, guide, RECIPE_CASES[:2])

    @card_files({**RECIPE_FILES, **STOCK_MENU})
    @walkthrough('View menu icons after loading recipes for card films')
    def card_recipe_menu_icons(camera, guide):
        view_recipe_icons(camera, guide, RECIPE_CASES[2:])
