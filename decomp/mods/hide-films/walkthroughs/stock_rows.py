"""HIDE FILMS on XP5 bodies: the saved hidden films leave the stock FILM SIMULATION list, except the film in use.

    python -m decomp.tools.mod build --target xs20-330 --mode image --mod hide-films
    python -m tools.walkthroughs run --target xs20-330 --mods hide-films \\
        --build BUILD_DIR --mode integration --only hide-films/stock_rows --out OUT
"""
import json

from fujimod.walkthroughs import walkthrough

from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.films.stock_list_xp5 import film_setting, open_film_list, reachable
from tools.walkthroughs.fixtures import card_files

FILM_SETTING = film_setting()
# Stock film keys (lib/stock-settings/include/fm_stock_film_names.def).
PROVIA, VELVIA, ASTIA, SEPIA = 0, 3, 1, 5
LOAD_TRIES = 5


def _hiding(*names):
    return card_files({'FUJIMOD/SETTINGS.JSN': json.dumps({'hide_films': {'hidden': list(names)}}).encode()})


def _films(camera, guide, hidden):
    """The films the stock list offers once HIDE FILMS has read the SD card.

    The first film list stock builds asks HIDE FILMS for its hidden films, which starts reading the
    settings file; until that read finishes every film is offered, so the list is opened again."""
    for _ in range(LOAD_TRIES):
        menu = open_film_list(camera, guide, FILM_SETTING)
        offered = reachable(camera)
        camera.return_to_shooting()
        if not hidden & set(offered):
            return menu, offered
        camera.settle(2_000_000_000)
    raise AssertionError(f'the FILM SIMULATION list still offers hidden films {sorted(hidden & set(offered))}')


@_hiding('velvia', 'sepia')
@needs_built('lib-stock-settings/xp5/film-rows')
@walkthrough('Hidden films leave the FILM SIMULATION list', feature='hide_films')
def hidden_rows(camera, guide):
    menu, offered = _films(camera, guide, {VELVIA, SEPIA})
    with guide.step('FILM SIMULATION offers neither Velvia nor SEPIA, and still offers PROVIA and ASTIA'):
        assert VELVIA not in offered and SEPIA not in offered, offered
        assert {PROVIA, ASTIA} <= set(offered), offered
        assert set(offered) <= {row['value'] for row in menu['raw_items']}, offered


@_hiding('provia', 'velvia')
@needs_built('lib-stock-settings/xp5/film-rows')
@walkthrough('The film in use stays in the FILM SIMULATION list when it is hidden', feature='hide_films')
def film_in_use(camera, guide):
    _, offered = _films(camera, guide, {VELVIA})
    with guide.step('FILM SIMULATION still offers PROVIA, the film in use, but not Velvia'):
        assert offered[0] == PROVIA, offered
        assert VELVIA not in offered, offered
