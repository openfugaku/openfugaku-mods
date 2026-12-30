"""Movie FILM SIMULATION on the X-T20, checked in the movie live view.

The emulated X-T20 does not record. With the drive dial on MOVIE its firmware builds the
movie's color block, so a guide chooses the movie film in the menu and reads the color the
image pipeline gets: the film's own, not that of the film the stills keep."""
import json

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.films import xpp
from tools.walkthroughs.films.catalog import CARD_FILES, card_film_fixture
from tools.walkthroughs.films.observe import wait_loaded
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.navigation import select_value

SETTING = ref(menu='movie_film_item')
FILES, IDS = card_film_fixture()
# The picker's order after SAME AS STILLS: FM_FilmNames, the added films, then the card films.
STOCK = ('provia', 'velvia', 'astia', 'classic_chrome', 'pro_neg_hi', 'pro_neg_std',
         'monochrome', 'mono_ye', 'mono_r', 'mono_g', 'sepia')
SLUGS = (*STOCK, *xpp.recipes(), *(f'card_{ident}' for ident in IDS))


def _choose(camera, guide, index, label):
    camera.return_to_shooting()
    with guide.step(t'Choose {SETTING.path()}'):
        camera.select_menu_item(SETTING)
    camera.open_menu_item(SETTING)
    with guide.step(f'Choose {label}'):
        select_value(camera, index)
    camera.press('menu')
    camera.return_to_shooting()


def _wait_saved(camera, same_as_stills):
    # The document leaves out a setting at its default, SAME AS STILLS.
    camera.wait_until(lambda: (section := saved_settings.section(camera, 'movie', {})) is not None
                      and (section.get('film_simulation', 'same_as_stills') == 'same_as_stills') == same_as_stills,
                      'the movie film saved', seconds=10)


def _wanted(camera, guide, slug):
    """The film's color as the stills show it, by a choice of its own."""
    if slug in STOCK:
        return xpp.stock_choice(slug), xpp.base_color(camera, guide, slug)
    card = None
    if slug.startswith('card_'):
        ident = int(slug.removeprefix('card_'))
        card = ident, json.loads(CARD_FILES[f'FUJIMOD/FILMS/{ident}.JSN'])
    film, _ = xpp.named_choice(camera, guide, slug, card=card)
    return film, film.expected


def choice(index):
    """Movie film `index` of the picker; 0 is SAME AS STILLS."""
    slug = 'velvia' if index == 0 else SLUGS[index - 1]

    @card_files({**FILES, saved_settings.SETTINGS: b'{"films":{"hidden":[]}}\n'})
    @walkthrough(f'Show movie film {index} in the movie live view')
    def selected(camera, guide):
        camera.set_focus_mode('mf')
        wait_loaded(camera, IDS)
        film, wanted = _wanted(camera, guide, slug)
        still = 'velvia' if index == 0 or slug != 'velvia' else 'astia'
        still_color = xpp.base_color(camera, guide, still)
        stored = xpp.stored_films(camera)
        if index == 0:
            _choose(camera, guide, 1, 'PROVIA')      # SAME AS STILLS is a change only from another film
            _wait_saved(camera, False)
        else:
            assert wanted != still_color, (film.label, 'looks like the film the stills keep')
        _choose(camera, guide, index, film.label if index else 'SAME AS STILLS')
        _wait_saved(camera, index == 0)
        assert xpp.color(camera) == still_color, 'The movie film changed the stills'

        def verify(camera, guide):
            xpp.turn_to_movie(camera, guide)
            with guide.step(f'View {film.label} in the movie live view', hold=2):
                camera.wait_until(lambda: xpp.color(camera) == wanted, f'{film.label} in the movie live view',
                                  seconds=5)
                assert camera.word('film_sims_active') == film.active
                assert xpp.stored_films(camera) == stored, 'The movie film replaced the stills film'
        camera.verify_option('movie_film_item', index, verify)
    selected.walkthrough_factory = True
    return selected
