"""X-T4 2.12: SHOOTING MENU > FILM SIMULATION. The films the mod adds end the list (choice keys from 0x20,
lib/films/three-film-choice), after every stock film. Each is chosen with the keys, held by the mod (`film_choice_key`,
`film_sims_active`) and is the film the list opens on again; the stock film is then restored."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import tree_nav as nav
from tools.walkthroughs.fixtures import card_files

ROW = 'FILM SIMULATION'
FIRST_ADDED_KEY = 0x20          # lib/films/three-film-choice FILM_BODY_FIRST; the stock films' keys are below it
NESTED = 0x40000000             # FM_STOCK_ACTION_NESTED_KEY: an option of a stock group (ACROS's)
# lib/films/three-film-choice FILM_BODY_NAMES: the added films in key order; film_xt4_name_<name> is the list's name, a
# struct xpp_menu_text (magic word, then the string's address).
ADDED = ('nostalgic_neg', 'reala_ace', 'neutral', 'positive_film')


def _name(camera, film):
    text = camera.u32(camera.mod_address(f'film_xt4_name_{film}') + 4)
    return camera.read(text, 32).split(b'\0')[0].decode('ascii')


def _held(camera):
    """The mod's chosen key, and the active added film (1 + its index, 0 for a stock film)."""
    return camera.mod_value('film_choice_key'), camera.mod_value('film_sims_active')


@card_files(nav.DEFAULT_LOOK)
@walkthrough('Choose the added films on the X-T4', role='test')
def added_films(camera, guide):
    start = _held(camera)
    assert start[1] == 0, start
    with guide.step(f'Choose SHOOTING MENU > {ROW}'):
        nav.open_menu(camera)
        nav.find_label(camera, ROW)
    _, seen = nav.open_live(camera, ROW)
    keys, original = list(seen.option_keys[:seen.live_count]), seen.live_current
    added = [index for index, key in enumerate(keys) if key >= FIRST_ADDED_KEY and not key & NESTED]
    assert [keys[index] for index in added] == [FIRST_ADDED_KEY + n for n in range(len(ADDED))], [hex(k) for k in keys]
    assert added == list(range(len(keys) - len(ADDED), len(keys))), added
    for n, index in enumerate(added):
        name = _name(camera, ADDED[n])
        nav.live_to(camera, ROW, index)
        assert nav.text(nav.observed(camera).live_name) == name, (nav.text(nav.observed(camera).live_name), name)
        with guide.step(f'Choose {ROW} > {name}'):
            nav.live_apply(camera, ROW, index, keys[index])
        assert _held(camera) == (keys[index], n + 1), (name, _held(camera))
        _, seen = nav.open_live(camera, ROW)
        assert seen.live_current == index, (name, seen.live_current, index)
    with guide.step(f'Choose {ROW} > the stock film'):
        nav.live_apply(camera, ROW, original, keys[original])
    assert _held(camera) == start, (start, _held(camera))
    nav.close_menu(camera)
    assert camera.focal_health().error == 0
