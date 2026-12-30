"""X-T4 2.12: with the STILL/MOVIE switch at MOVIE the Focal page lists the tabs of stock's movie menu.

The X-T4 has a menu of its own for movies (MOVIEMENU_TAB_TBL, first tab key 0x5e, MOVIE SETTING at 0x014f44a0), as
the X-S10 has: MOVIE SETTING, IMAGE QUALITY SETTING, AF/MF SETTING, AUDIO SETTING, TIME CODE SETTING and SET UP. The
target names that first tab key and the movie record mode (`FOCALIZED_XT3_MOVIE_FIRST_TAB_KEY`,
`FOCAL_XT3_RECORD_MODE_MOVIE`). Back at STILL the page lists the still menu's tabs again."""
import json

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav
from emulator.viewer.xt4_212.walkthrough import MOVIE_MODE

MOVIE = json.loads(MOVIE_MODE.read_text())   # the record-mode byte and the STILL/MOVIE lever
MOVIE_TABS = ['MOVIE SETTING', 'IMAGE QUALITY SETTING', 'AF/MF SETTING', 'AUDIO SETTING', 'TIME CODE SETTING',
              'SET UP']
STILL_TABS = ['IMAGE QUALITY SETTING', 'AF/MF SETTING', 'SHOOTING SETTING']


def _switch(camera, position, value):
    camera.set_input(MOVIE['lever']['control'], 'position', position=position)
    camera.wait_until(lambda: camera.read(MOVIE['address'], 1)[0] == value, f'the record mode at {position}', seconds=5)


@walkthrough('The Focal page lists the movie menu at MOVIE on the X-T4', role='test')
def movie_tabs(camera, guide):
    with guide.step('Turn the STILL/MOVIE switch to MOVIE'):
        _switch(camera, 'MOVIE', MOVIE['movie'])
    nav.open_page(camera)
    titles = nav.tab_titles(camera)
    assert titles == MOVIE_TABS, titles
    nav.rail_to(camera, nav.tab_index(camera, 'IMAGE QUALITY SETTING'))
    with guide.step('At MOVIE: the movie IMAGE QUALITY SETTING tab'):
        rows = nav.row_labels(camera)
    assert rows[0] == 'FILM SIMULATION' and 'INTERFRAME NR' in rows, rows
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    with guide.step('At MOVIE: SET UP'):
        rows = nav.row_labels(camera)
    assert rows[0] == 'USER SETTING' and 'FUJIMOD SET-UP' in rows, rows
    nav.close_page(camera)
    with guide.step('Turn the STILL/MOVIE switch to STILL'):
        _switch(camera, 'STILL', MOVIE['still'])
    nav.open_page(camera)
    titles = nav.tab_titles(camera)
    with guide.step('At STILL: the still menu'):
        pass
    assert titles[:len(STILL_TABS)] == STILL_TABS and 'TIME CODE SETTING' not in titles, titles
    nav.close_page(camera)
    assert camera.focal_health().error == 0
