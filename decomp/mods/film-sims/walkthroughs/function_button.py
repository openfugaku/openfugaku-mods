"""Assign the stock film function and operate every value through native Fn."""
from tools.walkthroughs.films.selection import selected_film
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files

from tools.walkthroughs.films.catalog import CARD_FILES, catalog, target_builtins
from tools.walkthroughs.films.observe import assert_recipe_applied, open_film_fn, wait_loaded
from tools.walkthroughs.films.choices import choose_film, expected_recipe
from tools.walkthroughs.navigation import select_value
from .prepared import CARD_FILMS
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.films.catalog import CARD_LOADER


@card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Assign Film Simulation to Fn')
def assign_film(camera, guide):
    assignment = camera.function_assignment_node
    physical_fn = ref(menu='ui_qfn_fn_buttons_node', key=camera.function_button_selector)
    film_function = ref(menu='ui_qfn_fn_assignment_node', key=8, via=physical_fn)
    with guide.step(f'Press and hold Fn{camera.function_button_selector+1}'):
        camera.hold_until('fn', lambda menu: menu['pointer'] == assignment
                          and menu['selected_item'] is not None and bool(menu['raw_items']))
    with guide.step(t'Choose {film_function}'):
        select_value(camera, 8)
        assert camera.menu()['selected_item']['value'] == 8, (
            f'Expected Film Simulation Fn assignment key 8; observed {camera.menu()}')
    camera.press('menu')
    camera.return_to_shooting()
    with guide.step('Film Simulation Fn picker'):
        open_film_fn(camera)
    camera.press('back', navigation=True)
    camera.return_to_shooting()


def _choice(index):
    @card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
    @walkthrough(f'Film Simulation Fn choice {index+1}', start_from=assign_film)
    def choices(camera, guide):
        wait_loaded(camera, CARD_FILMS)
        choose_film(camera, guide, 1)
        film = catalog(camera).films[index]
        open_film_fn(camera)
        with guide.step(f'Choose {film.label}'):
            camera.until('down', lambda menu: menu['selected_item']['value'] == film.key, len(catalog(camera).films)+1)
            assert camera.menu()['selected_item']['value'] == film.key, (film, camera.menu())
        camera.press('menu')
        camera.return_to_shooting()
        def verify_result(camera, guide):
            with guide.step(f'View {film.label} in shooting'):
                assert selected_film(camera) == film.value
                assert_recipe_applied(camera, expected_recipe(camera, index))
        camera.verify_option('film_picker', index, verify_result)
    choices.walkthrough_factory = True
    # Card choices show films the SD card loader reads from CARD_FILES.
    return needs_linked(CARD_LOADER)(choices) if index >= len(target_builtins()) else choices


for _first in range(len(target_builtins())+len(CARD_FILMS)):
    globals()[f'film_choice_{_first+1:02}'] = _choice(_first)
