"""X-T4 2.12: the release's Film simulations flow (tools/walkthroughs/release-heroes.json): every film SHOOTING MENU >
FILM SIMULATION offers is chosen with the keys, shown in the shooting view and still held when the list opens again.

The guides carry the shared flow's names (../hero.py) and part the films as it does. On this body
ETERNA, CLASSIC Neg. and ETERNA BLEACH BYPASS are stock's, ACROS is a group of stock's, and SD card films are not
ported, so the mod's own films are NOSTALGIC Neg., REALA ACE, Neutral and Positive Film. The card's settings hide no
film."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import tree_nav as nav
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.heroes import observe_options
from tools.walkthroughs.stock_choices import NESTED, nested_key

ROW = 'FILM SIMULATION'
OPTIONS = 'film_rows'                   # lib/films/picker/xpp/choice.c: the image's added rows of this setting
ITEM = 'lib-menu-stock-choices/' + OPTIONS
VISIBLE_FILMS = card_files({'FUJIMOD/SETTINGS.JSN': b'{"menu":{},"films":{"hidden":[]}}\n'})
FIRST_ADDED_KEY, NEUTRAL = 0x20, 0x22   # lib/films/three-film-choice FILM_BODY_FIRST, and its third film
SEPIA = 5
ACROS = tuple(nested_key(0x12, key) for key in (0x13, 0x15, 0x14, 0x16))
MONOCHROME = tuple(nested_key(7, key) for key in (8, 10, 9, 11))
# Stock draws these films' trade names as one pictogram, ahead of the rest of the caption.
WORDMARKS = {0: 'PROVIA', 3: 'Velvia', 1: 'ASTIA', 0x10: 'ETERNA', **dict.fromkeys(ACROS, 'ACROS')}


def _added(key):
    return FIRST_ADDED_KEY <= key < NESTED


def _open(camera):
    """FILM SIMULATION's list, from the shooting screen or the menu."""
    nav.open_menu(camera)
    nav.find_label(camera, ROW)
    return nav.open_live(camera, ROW)[1]


def _record_films(camera, guide, includes):
    """Choose each offered film whose key `includes`, the one the camera is set to last."""
    seen = _open(camera)
    keys, original = list(seen.option_keys[:seen.live_count]), seen.live_current
    with guide.step(f'Open {ROW}'):
        observe_options(camera, guide, ITEM)
    wanted = sorted((at for at, key in enumerate(keys) if includes(key)), key=lambda at: at == original)
    assert wanted, [hex(key) for key in keys]
    for at in wanted:
        key, slots = keys[at], camera.mod_value('film_sims_slot_calls')
        nav.live_to(camera, ROW, at)
        assert nav.drawn(nav.observed(camera).live_name), hex(key)
        name = WORDMARKS.get(key, '') + nav.text(nav.observed(camera).live_name)
        with guide.step(name):
            nav.live_apply(camera, ROW, at, key)

        def verify(camera, guide):
            nav.close_menu(camera)
            with guide.step(f'{name} shooting view'):
                camera.settle(nav.PAGE_QUIET)
                held = camera.mod_value('film_choice_key'), camera.mod_value('film_sims_active')
                assert held == ((key, key - FIRST_ADDED_KEY + 1) if _added(key) else (0, 0)), (name, held)
                # Stock asked for the film's processing again.
                assert camera.mod_value('film_sims_slot_calls') != slots, name

        camera.verify_option(OPTIONS, camera.menu_inventory.items[
            camera.menu_inventory.symbols[OPTIONS]]['native']['keys'].index(key), verify)
        seen = _open(camera)
        assert seen.live_current == at, (name, seen.live_current, at)
    nav.live_back(camera, ROW)
    nav.close_menu(camera)
    assert camera.focal_health().error == 0


@VISIBLE_FILMS
@walkthrough('Added color film simulations on the X-T4', role='test', feature='film_simulation')
def film_simulation(camera, guide):
    _record_films(camera, guide, lambda key: _added(key) and key < NEUTRAL)


@VISIBLE_FILMS
@walkthrough('Stock color film simulations on the X-T4', role='test', feature='film_simulation')
def stock_color_films(camera, guide):
    _record_films(camera, guide, lambda key: key < FIRST_ADDED_KEY and key != SEPIA)


@VISIBLE_FILMS
@walkthrough('Stock Monochrome and Sepia on the X-T4', role='test', feature='film_simulation')
def stock_monochrome_films(camera, guide):
    _record_films(camera, guide, lambda key: key == SEPIA or key in MONOCHROME)


@VISIBLE_FILMS
@walkthrough('Neutral and ACROS on the X-T4', role='test', feature='film_simulation')
def neutral_acros_and_card_films(camera, guide):
    _record_films(camera, guide, lambda key: key in ACROS or _added(key) and key >= NEUTRAL)
