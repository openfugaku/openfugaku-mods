"""Stock film Q tile: every value is shown independently of Fn coverage."""
from tools.walkthroughs.films.selection import picker, selected_film
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from tools.walkthroughs.films.catalog import CARD_FILES, catalog, target_builtins
from tools.walkthroughs.films.observe import assert_recipe_applied, live_frame, open_film_q, wait_loaded
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.films.catalog import CARD_LOADER
from tools.walkthroughs.films.choices import choose_film, expected_recipe, picker_order
from tools.walkthroughs.films.icons import assert_q_icon, film_slug
from .prepared import CARD_FILMS


def _film_displays(camera, guide, indices):
    wait_loaded(camera, CARD_FILMS)
    films, order = catalog(camera).films, picker_order(camera)
    values = [film.value for film in order]
    indices = sorted(indices, key=lambda index: order.index(films[index]))
    # Start beside the first Q choice while still requiring a native commit.
    first = order.index(films[indices[0]])
    choose_film(camera, guide, films.index(order[(first - 1) % len(order)]))
    for index in indices:
        film = films[index]
        tile = open_film_q(camera)
        with guide.step('Choose the Film Simulation tile'):
            camera.select_q_tile(tile // 4 + 1, tile % 4 + 1)
            assert camera.menu()['selected_item']['child_pointer'] == picker(camera,'film_q_picker')['node']
        current, target = values.index(selected_film(camera)), values.index(film.value)
        direction = 1 if (target-current) % len(values) <= (current-target) % len(values) else -1
        for _ in range(len(values)+1):
            if selected_film(camera) == film.value:
                break
            camera.dial(direction)
        else:
            raise AssertionError(f'The stock Q tile cannot select {film.label}')
        with guide.step(f'Film Simulation Q: {film.label}'):
            assert camera.menu()['selected_item']['child_pointer'] == picker(camera,'film_q_picker')['node']
            assert selected_film(camera) == film.value
        assert_q_icon(camera, guide, film.key, film_slug(film), tile)
        camera.half_press_shutter()
        with guide.step(f'View {film.label} in shooting'):
            assert selected_film(camera) == film.value
            assert_recipe_applied(camera, expected_recipe(camera, index))
            frame = live_frame(camera)
            assert frame['width'] > 0 and frame['height'] > 0


def _display_group(first, last, card):
    @card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
    @walkthrough(f'Film Simulation Q: {"card" if card else "built-in"} films {first+1}-{last}')
    def displays(camera, guide):
        offset = len(catalog(camera).builtins) if card else 0
        _film_displays(camera, guide, [offset + index for index in indices])
    indices = list(range(first, last))
    displays.walkthrough_factory = True
    # Card films come from the SD card loader reading CARD_FILES.
    return needs_linked(CARD_LOADER)(displays) if card else displays


# Each option still includes Q acceptance and its shooting look. Bound each
# guide's catalog segment as the built-in and card catalogs grow.
for _card, _count in ((False, len(target_builtins())), (True, len(CARD_FILMS))):
    for _first in range(0, _count, 6):
        _last = min(_first + 6, _count)
        _kind = 'card' if _card else 'builtins'
        globals()[f'film_displays_{_kind}_{_first+1:02}_{_last:02}'] = _display_group(_first, _last, _card)
