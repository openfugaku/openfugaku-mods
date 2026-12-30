"""X-S10 3.11: the FILM SIMULATION row of the Focal menu with ACROS or MONOCHROME and their filters.

FILM SIMULATION's list, still and movie, has one row for ACROS and one for MONOCHROME. Neither has a value of its own:
each opens the list of its filters, and the setting then holds the filter's key. Stock's menu row shows the filter's
badge (stock boots of this emulator, still and movie). The Focal row was empty for still ACROS and for both movie
groups: their keys are not rows of the film list itself, and the page took ACROS and MONOCHROME for rows that open a
page of settings, which show no value.

The picture is the check: a badge in the place stock's is, for each film and different from every other one's. The bytes
are stock's, live settings bank +0x2e9 (still) and +0x2ea (movie)."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, movie_recording_inputs

from emulator.viewer.xs10_311 import focal_nav as nav

menu = import_module('decomp.mods.focalized-ui.xs10.walkthroughs.menu')

ROW = 'FILM SIMULATION'
STILL, MOVIE = menu.BANK + 0x2e9, menu.BANK + 0x2ea
FILMS = {'PROVIA': 0x00, 'ACROS': 0x13, 'ACROS+Ye': 0x15, 'ACROS+R': 0x14, 'ACROS+G': 0x16,
         'MONOCHROME': 0x08, 'MONOCHROME+Ye': 0x0a, 'MONOCHROME+R': 0x09, 'MONOCHROME+G': 0x0b}
# The value column of the page's rows on the 720 x 480 screen: the first row's top and the rows' pitch.
VALUE_LEFT, VALUE_RIGHT, FIRST_ROW, PITCH = 510, 690, 60, 48
STOCK_BADGE = 528, 585                  # the columns stock's still row draws every filter's badge in


def _badge(camera):
    """The pixels of the focused row's value column."""
    current = nav.state(camera)
    top = FIRST_ROW + PITCH * (current.row - current.top)
    return tuple(camera.pixels((VALUE_LEFT, top + 6, VALUE_RIGHT, top + PITCH - 6)))


def _ink(badge):
    """(left, right) on the screen of what stands on the row's plain background, or None on an empty row."""
    width, back = VALUE_RIGHT - VALUE_LEFT, sum(badge[-1])
    columns = [at % width for at, pixel in enumerate(badge) if abs(sum(pixel) - back) > 180]
    return (VALUE_LEFT + min(columns), VALUE_LEFT + max(columns) + 1) if columns else None


def _film_rows(camera, guide, byte):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, menu.IMAGE_QUALITY))
    shown = {}
    for film, key in FILMS.items():
        nav.open_picker(camera, ROW)
        for _ in range(nav.state(camera).choices):
            before = nav.state(camera)
            if before.choice_key == key:
                break
            camera.press('down', until=lambda before=before: nav.state(camera).choice != before.choice,
                         description='the next film')
        assert nav.state(camera).choice_key == key, (film, hex(nav.state(camera).choice_key))
        nav.apply_choice(camera, nav.state(camera).choice)
        camera.wait_until(lambda key=key: camera.read(byte, 1)[0] == menu.STOCK_FILMS[key],
                          f'the camera to hold {film}')
        nav.goto_row(camera, ROW)
        with guide.step(f'{ROW} with {film}'):
            shown[film] = _badge(camera)
        ink = _ink(shown[film])
        assert ink, f'the row shows no value with {film}'
        # The film's name, as text or as the picker's artwork, is up to three times as wide as the badge.
        assert all(abs(a - b) <= 4 for a, b in zip(ink, STOCK_BADGE)), (film, ink, STOCK_BADGE)
    assert len(set(shown.values())) == len(FILMS), [
        (a, b) for a in shown for b in shown if a < b and shown[a] == shown[b]]
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@card_files(menu.EVERY_FILM)
@walkthrough('The FILM SIMULATION row shows ACROS and MONOCHROME with their filters on the X-S10', role='test')
def still_films(camera, guide):
    camera.set_mode_dial('M')
    _film_rows(camera, guide, STILL)


@movie_recording_inputs
@card_files(menu.EVERY_FILM)
@walkthrough('The movie FILM SIMULATION row shows ACROS and MONOCHROME with their filters on the X-S10', role='test')
def movie_films(camera, guide):
    camera.set_mode_dial('F')
    _film_rows(camera, guide, MOVIE)
