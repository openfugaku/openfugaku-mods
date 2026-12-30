"""X-S10 3.11: MOVIE MENU RESET takes an added movie film back, and STILL MENU RESET leaves it.

On a stock boot (no mods, emulator, 2026-12-26) a confirmed MOVIE MENU RESET puts the movie FILM SIMULATION back to
PROVIA/STANDARD (the settings store's +0x2ea), and STILL MENU RESET does not write it. An added movie film stands on
PROVIA, so it stayed in use after the reset. The row and the film the live view develops are read before and after."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import movie_recording_inputs

from decomp.mods.focalized_ui.xs10.walkthroughs.stock_actions import answer_reset
from emulator.viewer.xs10_311 import focal_nav as nav

picker = import_module('decomp.mods.movie-film.walkthroughs.stock-menu.menu')

FILM = 'reala_ace'
INDEX = picker.ADDED.index(FILM)
KEY = picker.FIRST_ADDED_KEY + INDEX


def _row(camera):
    """The value the movie FILM SIMULATION row shows."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, picker.TAB))
    nav.goto_row(camera, picker.ROW)
    value = nav.focused(camera)[1]
    nav.close_page(camera)
    return value


def _held(camera):
    return camera.mod_value('movie_film_choice_key'), camera.mod_value('film_sims_active')


def _reset(camera, guide, name):
    record = camera.catalog.modes['record']
    answer_reset(camera, guide, name)
    camera.wait_until(lambda: not camera.menu_open() and camera.mode() == record and camera._drawn(),
                      'the shooting screen after the reset', seconds=10)


@movie_recording_inputs
@walkthrough('MOVIE MENU RESET takes an added movie film back on the X-S10', role='test')
def movie_menu_reset(camera, guide):
    camera.set_mode_dial('F')
    stock = _row(camera)
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, picker.TAB))
    opened = nav.open_picker(camera, picker.ROW)
    index = opened.choices - len(picker.ADDED) + INDEX      # the added films end the list
    nav.move_choice(camera, index)
    name = picker._name(camera, FILM)
    with guide.step(f'Choose {picker.ROW} > {name} for movies'):
        nav.apply_choice(camera, index)
    nav.close_page(camera)
    camera.wait_until(lambda: _held(camera) == (KEY, INDEX + 1), f'the live view with {name}', seconds=5)

    _reset(camera, guide, 'STILL MENU RESET')
    assert _row(camera) == name and _held(camera)[0] == KEY, _held(camera)
    _reset(camera, guide, 'MOVIE MENU RESET')
    camera.wait_until(lambda: _held(camera) == (0, 0), 'the live view without an added film', seconds=5)
    with guide.step('The movie film after MOVIE MENU RESET'):
        value = _row(camera)
    assert value == stock, (value, stock)
    assert camera.focal_health().error == 0, camera.focal_health()
