"""POWER OFF from inside every kind of FujiMod menu screen completes as stock's.

Stock's power-off selector requests a menu close (2) named after the open
menu's id. For a card page that id is a leased root (0xa1, 0xa2, 0x8e) that
ui_handle_option_action does not know, so without lib/menu's completion
(README.md, "POWER OFF with a card page open") the close never completes, the
UI stays in the menu state and the shutdown sequence never releases the
supply hold: the camera cannot be turned off. Each guide opens one screen,
turns POWER off and requires the supply hold released within SHUTDOWN_SECONDS
of guest time (stock takes about half a second from live view), then boots.
"""
from fujimod.walkthroughs import ref, walkthrough
from emulator.viewer.native_menu import TICKS_PER_SECOND
from tools.walkthroughs.fixtures import card_files

from .shutter import _aspect_files
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.framing.rows import ratio_page

# Stock releases the hold ~0.5 s after the switch from live view or the
# SHOOTING MENU in the emulator; a card page must not be slower than this.
SHUTDOWN_SECONDS = 3
GRAIN = ref(menu='film_grain_effect_item')
HALATION = ref(menu='halation_item')                 # row of SHOOTING MENU > FILM EFFECTS
SHAPE_PAGE = ref(menu='shape_item')
ASPECT_ROW = ref(menu=ratio_page(0))
PHOTOMETRY = ref(menu='ui_shooting_menu_node', key=0x14)


def power_off_and_on(camera, guide, label):
    """POWER off, assert the supply hold is released in time, cold boot."""
    old = camera.board
    start = old.virtual_ticks
    with guide.fixture(f'Turn POWER off {label} and on again'):
        camera.power_cycle()
    seconds = (old.virtual_ticks - start) / TICKS_PER_SECOND
    guide.report['shutdown_seconds'] = seconds
    print('POWER OFF released the supply hold after', round(seconds, 3), 's', flush=True)
    assert seconds <= SHUTDOWN_SECONDS, ('POWER OFF took longer than stock', seconds, SHUTDOWN_SECONDS)


def _open(camera, guide, target, title):
    camera.select_menu_item(target)
    with guide.step(title):
        camera.open_menu_item(target)


@walkthrough('POWER OFF from live view')
def live_view(camera, guide):
    camera.set_focus_mode('mf')
    camera.return_to_shooting()
    with guide.step('Live view'):
        pass
    power_off_and_on(camera, guide, 'in live view')


@walkthrough('POWER OFF with the SHOOTING MENU open')
def shooting_menu(camera, guide):
    camera.set_focus_mode('mf')
    with guide.step('Open the SHOOTING MENU on GRAIN EFFECT'):
        camera.select_menu_item(GRAIN)
    power_off_and_on(camera, guide, 'with the SHOOTING MENU open')


@walkthrough('POWER OFF inside a stock value popout (PHOTOMETRY, control)')
def stock_popout(camera, guide):
    camera.set_focus_mode('mf')
    _open(camera, guide, PHOTOMETRY, 'Open PHOTOMETRY')
    power_off_and_on(camera, guide, 'inside PHOTOMETRY')


@walkthrough('POWER OFF inside a card page (GRAIN EFFECT)')
def card_page(camera, guide):
    camera.set_focus_mode('mf')
    _open(camera, guide, GRAIN, 'Open GRAIN EFFECT')
    power_off_and_on(camera, guide, 'inside GRAIN EFFECT')


@walkthrough('POWER OFF inside a popup over a card page (GRAIN EFFECT row)')
def card_popup(camera, guide):
    camera.set_focus_mode('mf')
    _open(camera, guide, GRAIN, 'Open GRAIN EFFECT')
    with guide.step('Open the first row'):
        camera.press('right', navigation=True)
    power_off_and_on(camera, guide, 'inside a GRAIN EFFECT popup')


@needs_built('halation')
@walkthrough('POWER OFF inside a nested card page (HALATION under FILM EFFECTS)')
def nested_card_page(camera, guide):
    camera.set_focus_mode('mf')
    _open(camera, guide, HALATION, 'Open FILM EFFECTS > HALATION')
    power_off_and_on(camera, guide, 'inside HALATION')


@needs_built('surround-view')
@walkthrough('POWER OFF inside SHAPE & ASPECT')
def shape_page(camera, guide):
    camera.set_focus_mode('mf')
    _open(camera, guide, SHAPE_PAGE, 'Open SHAPE & ASPECT')
    power_off_and_on(camera, guide, 'inside SHAPE & ASPECT')


# Row 0 of EDIT ASPECT RATIOS opens only with a custom ratio at its position.
@card_files(_aspect_files(0))
@needs_built('aspect-ratio')
@walkthrough('POWER OFF inside the aspect ratio page')
def aspect_ratio_page(camera, guide):
    camera.set_focus_mode('mf')
    _open(camera, guide, ASPECT_ROW, 'Open SHAPE & ASPECT > EDIT ASPECT RATIOS > first ratio')
    power_off_and_on(camera, guide, 'inside an aspect ratio page')


@walkthrough('POWER OFF with the Q menu open')
def q_menu(camera, guide):
    camera.set_focus_mode('mf')
    camera.return_to_shooting()
    with guide.step('Open Q'):
        camera.press('q')
    power_off_and_on(camera, guide, 'with Q open')
