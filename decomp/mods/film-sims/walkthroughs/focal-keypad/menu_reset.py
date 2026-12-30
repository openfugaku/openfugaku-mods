"""X-S10 3.11: SET UP > USER SETTING > RESET takes an added film back, as stock does with its own films.

On a stock boot (no mods, emulator, 2026-12-26) a confirmed STILL MENU RESET puts FILM SIMULATION back to
PROVIA/STANDARD: the settings store's film of P, S, A and M (+0x2e9) and that of AUTO and SP (+0x2eb, AUTO). INITIALIZE
runs the same reset. An added film stands on PROVIA, so stock's own setting does not change by the reset, and the film
stayed in use and on the card.

The guides answer stock's question with OK. The film has to be PROVIA in the store, in lib/films, in the processing
latch, in SETTINGS.JSN, on the FILM SIMULATION row and as the icon of the shooting screen (the picture with PROVIA at the
start is the reference), at once and after the next start. In still_menu_reset_auto the film is chosen at M and reset
with the dial at AUTO."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

from decomp.mods.focalized_ui.xs10.walkthroughs import rec_icons
from decomp.mods.focalized_ui.xs10.walkthroughs.stock_actions import answer_reset
from emulator.viewer.xs10_311 import focal_nav as nav

keep = import_module('decomp.mods.film-sims.walkthroughs.focal-keypad.keep')


def _reset(camera, guide, name):
    record = camera.catalog.modes['record']
    answer_reset(camera, guide, name)
    camera.wait_until(lambda: not camera.menu_open() and camera.mode() == record and camera._drawn(),
                      'the shooting screen after the reset', seconds=10)


def _icon(camera):
    return rec_icons._icon(camera, rec_icons.STILL_FILM_BOX)


def _taken_back(camera, guide, icon, text):
    camera.wait_until(lambda: keep._held(camera) == keep._reads(keep.PROVIA), 'the camera to hold PROVIA', seconds=5)
    with guide.step(f'The shooting screen {text}'):
        assert _icon(camera) == icon, "not PROVIA's icon"
    keep._shows(camera, guide, keep.PROVIA, f'FILM SIMULATION {text}')


@walkthrough('STILL MENU RESET takes an added film back on the X-S10', role='test')
def still_menu_reset(camera, guide):
    keep._started(camera)
    assert keep._held(camera) == keep._reads(keep.PROVIA), keep._held(camera)
    provia = _icon(camera)
    keep._choose(camera, guide, keep.NOSTALGIC, keep.SAVED_NAMES[keep.NOSTALGIC])
    assert _icon(camera) != provia
    _reset(camera, guide, 'STILL MENU RESET')
    _taken_back(camera, guide, provia, 'after STILL MENU RESET')
    camera.wait_until(lambda: keep._saved_film(camera) == '', 'SETTINGS.JSN to keep no film', seconds=30)

    keep._restart(camera, guide, 'Switch the camera off and start it again')
    _taken_back(camera, guide, provia, 'after the next start')
    assert keep._saved_film(camera) == '', keep._saved_film(camera)


@walkthrough('STILL MENU RESET with the dial at AUTO takes back the film chosen at M on the X-S10', role='test')
def still_menu_reset_auto(camera, guide):
    keep._started(camera)
    provia = _icon(camera)
    keep._choose(camera, guide, keep.REALA, keep.SAVED_NAMES[keep.REALA])
    keep._dial(camera, 'AUTO')
    _reset(camera, guide, 'STILL MENU RESET')
    camera.wait_until(lambda: keep._saved_film(camera) == '', 'SETTINGS.JSN to keep no film', seconds=30)
    keep._dial(camera, keep.MODE_DIAL)
    _taken_back(camera, guide, provia, 'at M after STILL MENU RESET at AUTO')


@walkthrough('INITIALIZE takes an added film back on the X-S10', role='test')
def initialize(camera, guide):
    keep._started(camera)
    keep._choose(camera, guide, keep.REALA, keep.SAVED_NAMES[keep.REALA])
    answer_reset(camera, guide, 'INITIALIZE')
    # Stock goes on to its first start (START, the language list): no shooting screen, so no live view takes the film
    # back in its processing latch yet. SETTINGS.JSN is written there all the same (lib/menu-stock-choices' menu_reset.c).
    camera.wait_until(lambda: nav.mod_int(camera, 'film_choice_key') == 0, 'the camera to keep no added film',
                      seconds=10)
    assert keep._store(camera, keep.STOCK_FILM_BYTE) == keep.STOCK_FILMS[keep.PROVIA], keep._held(camera)
    with guide.step('After INITIALIZE'):
        pass
    camera.wait_until(lambda: keep._saved_film(camera) == '', 'SETTINGS.JSN to keep no film', seconds=3)
