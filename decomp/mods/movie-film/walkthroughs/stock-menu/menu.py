"""X-S10 3.11: FILM SIMULATION of the movie menu on the Focal page. Every film movie-film adds to the movie picker
(choice keys from 0x20, after the stock films; the X-S10's movie list has no AUTO row) is chosen and applied through
the keypad, then the film it started on is chosen again.

The mode dial is turned to its movie position (F) first. There the record mode is the movie one and the Focal page
lists the tabs of the stock movie menu (MOVIEMENU_TAB_TBL, `FOCALIZED_XT3_MOVIE_FIRST_TAB_KEY`), whose IMAGE QUALITY
SETTING tab (MOVIEMENU_IMAGE_TBL) holds FILM SIMULATION; at a still position the page lists the REC menu, whose
MOVIE SETTING tab has no film row. The movie position starts the movie live view and its sound DMA, so the guide
selects the movie recording inputs.

The movie picker is the table lib/menu-stock-choices repointed to its film rows (`xpp_stock_film_movie_menu_rows`,
lib/menu-stock-choices/film-movie/xs10-311), a live picker as the stills one. Each apply is checked in RAM:
movie-film's chosen key (`movie_film_choice_key`), and the stills choice (`film_choice_key`) stays as it was, so the
two settings stay independent. The picker reopens on the film applied last."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import movie_recording_inputs

from emulator.viewer.xs10_311 import focal_nav as nav

ROW = 'FILM SIMULATION'
TAB = 'IMAGE QUALITY SETTING'
PROVIA = 0
FIRST_ADDED_KEY = 0x20  # lib/films/three-film-choice FILM_BODY_FIRST; the stock films' keys are below it
# lib/films/three-film-choice FILM_BODY_NAMES: the added films in key order; film_xt4_name_<name> is the picker name, a
# struct xpp_menu_text (magic word, then the string's address).
ADDED = ('nostalgic_neg', 'reala_ace', 'neutral', 'positive_film')


def _name(camera, film):
    text = camera.u32(camera.mod_address(f'film_xt4_name_{film}') + 4)
    return camera.read(text, 32).split(b'\0')[0].decode('ascii')


def _keys(camera):
    return camera.mod_value('movie_film_choice_key'), camera.mod_value('film_choice_key')


@movie_recording_inputs
@walkthrough('Choose the added movie films on the X-S10', role='test')
def added_movie_films(camera, guide):
    camera.set_mode_dial('F')
    stills = camera.mod_value('film_choice_key')
    assert camera.mod_value('movie_film_choice_key') == PROVIA
    nav.open_page(camera)
    with guide.step(f'Choose {TAB} > {ROW}'):
        nav.rail_to(camera, nav.tab_index(camera, TAB))
        opened = nav.open_picker(camera, ROW)
    original, count = opened.picker_current, opened.choices
    # The added films end the list: read them from the last choice back to the first stock one.
    added = []
    for index in range(count - 1, -1, -1):
        nav.move_choice(camera, index)
        key = nav.state(camera).choice_key
        if key < FIRST_ADDED_KEY:
            break
        added.append((index, nav.choice_label(camera), key))
    added.reverse()
    assert [key for _, _, key in added] == [FIRST_ADDED_KEY + n for n in range(len(ADDED))], added
    assert [label for _, label, _ in added] == [_name(camera, film) for film in ADDED], added
    assert [index for index, _, _ in added] == list(range(count - len(ADDED), count)), (count, added)
    nav.move_choice(camera, original)
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the picker to close')
    original_label = nav.focused(camera)[1]
    assert _keys(camera) == (PROVIA, stills), _keys(camera)
    applied = None
    for index, label, key in added:
        opened = nav.open_picker(camera, ROW)
        # The picker opens on the film the mod holds: the previous apply took.
        assert applied is None or opened.picker_current == applied, (applied, opened.picker_current)
        nav.move_choice(camera, index)
        with guide.step(f'Choose {ROW} > {label}'):
            nav.apply_choice(camera, index)
        assert nav.focused(camera) == (ROW, label), nav.focused(camera)
        assert _keys(camera) == (key, stills), (label, _keys(camera))
        applied = index
    opened = nav.open_picker(camera, ROW)
    assert opened.picker_current == applied, (applied, opened.picker_current)
    with guide.step(f'Choose {ROW} > {original_label}'):
        nav.apply_choice(camera, original)
    assert nav.focused(camera) == (ROW, original_label), nav.focused(camera)
    assert _keys(camera) == (PROVIA, stills), _keys(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
