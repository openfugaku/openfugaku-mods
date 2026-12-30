"""X-S10 3.11: the movie film is the film the camera develops in movie mode, and the stills film in a stills mode.

REALA ACE is chosen as the movie film on the Focal page at the mode dial's movie position (F), as the menu guide does,
with the stills film at PROVIA/STANDARD. lib/film-engine/xp4/movie answers lib/films' film selector with the movie choice only while the live-params
movie byte (`live_params_movie_cache`, X-S10 0x03316d05) reads 1, and the X-S10's film provider (lib/films/xt4)
records the film it latched for the profile in `film_sims_active` (1 + the added film's index, 0 for a stock film).

The guide checks both in RAM: at F the movie byte is 1 and the latched film is REALA ACE; at P the byte is 0 and the
latched film is the stills film (PROVIA, no added film); back at F, REALA ACE again. The two choices keep their values
throughout. The movie position starts the movie live view and its sound DMA, so the guide selects the movie recording
inputs, as the menu guide does.
"""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import movie_recording_inputs

from decomp.mods.movie_film.walkthroughs.stock_menu import menu as picker
from emulator.viewer.xs10_311 import focal_nav as nav

FILM = 'reala_ace'
INDEX = picker.ADDED.index(FILM)
KEY = picker.FIRST_ADDED_KEY + INDEX


def _state(camera):
    return dict(movie_mode=camera.read(camera.symbols['live_params_movie_cache'], 1)[0],
                active=camera.mod_value('film_sims_active'),
                movie_key=camera.mod_value('movie_film_choice_key'),
                stills_key=camera.mod_value('film_choice_key'))


def _diagnostics(camera):
    """The state with lib/films' counters: slot computations, substituted builds and live rebuilds."""
    return dict(_state(camera), slot_calls=camera.mod_value('film_sims_slot_calls'),
                applied=camera.mod_value('film_sims_applied'),
                rebuild_requests=camera.mod_value('film_xt4_rebuild_requests'),
                rebuild_syncs=camera.mod_value('film_xt4_rebuild_syncs'))


def _settled(camera, description, before=None, **expected):
    """Wait until the movie byte and the latched film read `expected`; a failure reports the counters, and
    `before`, the state before the choice."""
    try:
        camera.wait_until(lambda: all(_state(camera)[name] == value for name, value in expected.items()),
                          description, seconds=3)
    except TimeoutError:
        raise AssertionError(f'{description}: expected {expected}, read {_diagnostics(camera)}, '
                             f'before the choice {before}') from None
    return _state(camera)


@movie_recording_inputs
@walkthrough('Develop the movie film at F and the stills film at P on the X-S10', role='test')
def movie_film_follows_mode(camera, guide):
    camera.set_mode_dial('F')
    before = _diagnostics(camera)
    stills = camera.mod_value('film_choice_key')
    assert stills == picker.PROVIA, hex(stills)
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, picker.TAB))
    opened = nav.open_picker(camera, picker.ROW)
    # The added films end the list.
    index = opened.choices - len(picker.ADDED) + INDEX
    nav.move_choice(camera, index)
    name = picker._name(camera, FILM)
    assert (nav.state(camera).choice_key, nav.choice_label(camera)) == (KEY, name), hex(nav.state(camera).choice_key)
    with guide.step(f'Choose {picker.ROW} > {name} for movies'):
        nav.apply_choice(camera, index)
    assert camera.mod_value('movie_film_choice_key') == KEY, hex(camera.mod_value('movie_film_choice_key'))
    nav.close_page(camera)
    with guide.step(f'The movie live view develops {name}'):
        _settled(camera, 'the movie film at F', before, movie_mode=1, active=INDEX + 1)
    camera.set_mode_dial('P')
    with guide.step('Turn the mode dial to P: the stills film, PROVIA/STANDARD'):
        state = _settled(camera, 'the stills film at P', movie_mode=0, active=0)
    assert (state['movie_key'], state['stills_key']) == (KEY, stills), state
    camera.set_mode_dial('F')
    with guide.step(f'Turn the mode dial back to F: {name} again'):
        state = _settled(camera, 'the movie film at F again', movie_mode=1, active=INDEX + 1)
    assert (state['movie_key'], state['stills_key']) == (KEY, stills), state
