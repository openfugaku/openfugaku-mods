"""FILM SIMULATION and FILM EDITOR card previews."""
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.films.selection import selected_film
from tools.walkthroughs.films.choices import film_setting
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.heroes import observe_options
from tools.walkthroughs.films import xpp
from tools.walkthroughs.films.catalog import KNOWN_BUILTINS, catalog
from tools.walkthroughs.films.choices import drawn_labels, expected_recipe, picker_order
from tools.walkthroughs.films.observe import assert_recipe_applied
from tools.walkthroughs.framing.outcomes import commit_menu_choice
from tools.walkthroughs.target import stock_setting_row
from tools.walkthroughs.navigation import select_value
from tools.focalized_ui.drawn_text import drawn_texts

# Row keys are per body (X70 0x16); name the row by the setting it opens.
FILM_SIMULATION = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_FILM_SIM')
FILM_EDITOR = ref(menu='film_editor_item')
SATURATION = 2  # film home row and source group
VISIBLE_FILMS = card_files({'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n'})
STOCK_MONOCHROME = {5, 7, 8, 9, 10}


def _open_film_simulation(camera):
    camera.return_to_shooting()
    row = film_setting(camera)
    camera.select_menu_item(row)
    camera.open_menu_item(row)


@VISIBLE_FILMS
@walkthrough('Start just before the new films', role='test',
             feature='film_simulation')
def film_hero_ready(camera, guide):
    """SEPIA is the stock film just before ETERNA in the picker."""
    if xpp.selects_films(camera):
        xpp.base_color(camera, guide, 'sepia')
        return
    sepia = next(film for film in catalog(camera).builtins if film.label == 'SEPIA')
    _open_film_simulation(camera)
    with guide.step('Choose SEPIA'):
        select_value(camera, sepia.key)
    camera.press('menu')
    camera.return_to_shooting()
    assert selected_film(camera) == sepia.value, 'Fn did not commit the SEPIA starting film'


def _record_films_xpp(camera, guide, includes):
    """The X-T20's films are keys of the stock picker, so each is checked in the live view."""
    offered = {*xpp.BY_SLUG, *xpp.recipes()}
    slugs = [film.slug for film in (*KNOWN_BUILTINS, xpp.WARM_CHROME)
             if film.slug in offered and includes(film.value)]
    assert slugs, 'The film picker offers no films in this group'
    stock = {base: xpp.base_color(camera, guide, base) for base in ('provia', 'classic_chrome')}
    for slug in slugs:
        film = xpp.film_choice(camera, slug, stock)
        xpp.choose(camera, guide, film.key, film.label, group=film.group)
        xpp.assert_live(camera, guide, film)
        if film.active:
            assert xpp.color(camera) != stock['provia'], (film.label, 'leaves PROVIA on screen')


def _record_films(camera, guide, includes):
    """Record native commits and shooting results for one group of offered films."""
    if xpp.selects_films(camera):
        _record_films_xpp(camera, guide, includes)
        return
    linked = catalog(camera)
    picker = picker_order(camera)
    offered_keys = [film.key for film in picker]
    films = [film for film in picker if includes(film.value)]
    assert films, 'The film picker offers no films in this group'
    initial = selected_film(camera)
    films = [film for film in films if film.value != initial] + [
        film for film in films if film.value == initial]
    committed = None
    for film in films:
        _open_film_simulation(camera)
        menu = camera.menu()
        offered = [row['value'] for row, status in zip(
            menu['raw_items'], menu['item_statuses']) if status < 2]
        assert offered == offered_keys, offered
        if committed is not None:
            # The picker remembers the film the last choice committed.
            assert menu['selected_item']['value'] == committed.key, (committed.label, menu['selected_item'])
        with guide.step(film.label, hold=1.2, still=film.value == 15):
            if committed is None:
                observe_options(camera, guide, 'lib-films/picker/film_picker')
            select_value(camera, film.key)
            assert camera.menu()['selected_item']['value'] == film.key
            if film.value >= 200:
                # The picker draws the loaded film's name once its row settles:
                # the Focalized picker as a GL text, stock's as a text object.
                camera.wait_until(lambda: any(text.strip() == film.label for text in [
                    *(drawn_texts(camera.board, camera.symbols)
                      if 'FM_FocalHost__toolkit' in camera.symbols else ()),
                    *(row['text'] for row in drawn_labels(camera))]),
                    f'{film.label} drawn in the picker')
        commit_menu_choice(camera, capture=False)
        # A built-in card film's row label is its compiled document's name,
        # which the compiled catalog lists under the fixture card's name.
        index = next(i for i, entry in enumerate(linked.films) if entry.value == film.value)
        committed = film

        def verify(camera, guide):
            camera.return_to_shooting()
            with guide.step(f'{film.label} shooting view', hold=1.2):
                assert selected_film(camera) == film.value
                assert_recipe_applied(camera, expected_recipe(camera, index))

        camera.verify_option('film_picker', index, verify)


@VISIBLE_FILMS
@walkthrough('Added color film simulations', start_from=film_hero_ready, role='hero',
             feature='film_simulation', hero=FILM_SIMULATION)
def film_simulation(camera, guide):
    _record_films(camera, guide, lambda value: 14 <= value <= 18)


@VISIBLE_FILMS
@walkthrough('Stock color film simulations', start_from=film_hero_ready, role='test',
             feature='film_simulation')
def stock_color_films(camera, guide):
    _record_films(camera, guide, lambda value: value < 14 and value not in STOCK_MONOCHROME)


@VISIBLE_FILMS
@walkthrough('Stock Monochrome and Sepia', start_from=film_hero_ready, role='test',
             feature='film_simulation')
def stock_monochrome_films(camera, guide):
    _record_films(camera, guide, lambda value: value in STOCK_MONOCHROME)


@VISIBLE_FILMS
@walkthrough('Neutral, Acros, and SD card films', start_from=film_hero_ready, role='test',
             feature='film_simulation')
def neutral_acros_and_card_films(camera, guide):
    _record_films(camera, guide, lambda value: value >= 19)
