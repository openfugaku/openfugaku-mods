"""X-T4 2.12: SET UP > HIDE FILMS in the Focal menu: every film row set to HIDE and back to SHOW. The X-T3 guide's
steps; the SET UP tab is found by its title, since the X-T4 rail lists other tabs than the X-T3's.

Then one film is hidden, is gone from IMAGE QUALITY SETTING > FILM SIMULATION's picker, and is back once shown again."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav

SET_UP = 'SET UP'
IMAGE_QUALITY = 'IMAGE QUALITY SETTING'
WORDS = 8  # the hidden set of lib/films, the first field of FM_Films_list


def _listed(camera):
    """(the held film's key, every key FILM SIMULATION's picker lists); the picker closes on the held film."""
    nav.rail_to(camera, nav.tab_index(camera, IMAGE_QUALITY))
    opened = nav.open_picker(camera, 'FILM SIMULATION')
    original, keys = opened.picker_current, []
    for index in range(opened.choices):
        nav.move_choice(camera, index)
        keys.append(nav.state(camera).choice_key)
    nav.move_choice(camera, original)
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the picker to close')
    return keys[original], keys


def _set_film(camera, guide, film, choice):
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, 'HIDE FILMS')
    with guide.step(f'Choose HIDE FILMS > {film} > {choice}'):
        nav.set_row(camera, film, choice)
    nav.leave_group(camera)


@walkthrough('Hide and show every film on the X-T4', role='test')
def hide_films_rows(camera, guide):
    hidden = lambda: struct.unpack(f'<{WORDS}I', camera.read(camera.mod_address('FM_Films_list'), 4 * WORDS))
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, 'HIDE FILMS')
    films = nav.row_labels(camera)
    assert len(films) >= 2 and all(films), films
    shown, offered = hidden(), []
    for turn, film in enumerate(films):
        nav.goto_row(camera, film)
        first = dict(nav.window(camera))[film]
        assert first in ('SHOW', 'HIDE'), (film, nav.window(camera))
        if first == 'SHOW':
            offered.append(film)
        flipped = 'SHOW' if first == 'HIDE' else 'HIDE'
        nav.open_picker(camera, film)
        item = nav.picker_item(camera)
        assert item is not None, (film, 'the picker is no HIDE FILMS row of the mod')
        if turn == 0:
            assert nav.picker_choices(camera) == ['SHOW', 'HIDE'], film
        with guide.step(f'Choose HIDE FILMS > {film} > {flipped}'):
            nav.apply_choice(camera, ('SHOW', 'HIDE').index(flipped))

        def hidden_changed(camera, guide):
            with guide.step(f'View HIDE FILMS > {film} > {flipped}'):
                assert dict(nav.window(camera))[film] == flipped, (film, nav.window(camera))
                assert hidden() != shown, (film, 'the mod kept the hidden films', shown)
        camera.verify_option(item, ('SHOW', 'HIDE').index(flipped), hidden_changed)
        changed = hidden()
        nav.open_picker(camera, film)
        with guide.step(f'Choose HIDE FILMS > {film} > {first}'):
            nav.apply_choice(camera, ('SHOW', 'HIDE').index(first))

        def hidden_restored(camera, guide):
            with guide.step(f'View HIDE FILMS > {film} > {first}'):
                assert dict(nav.window(camera))[film] == first, (film, nav.window(camera))
                assert hidden() != changed and hidden() == shown, (
                    film, 'the mod keeps the wrong hidden films', shown, changed, hidden())
        camera.verify_option(item, ('SHOW', 'HIDE').index(first), hidden_restored)
    nav.leave_group(camera)
    held, listed = _listed(camera)
    # The film in effect stays in the picker, so its row says nothing: take the first row that leaves it there.
    for film in offered:
        _set_film(camera, guide, film, 'HIDE')
        now_held, left = _listed(camera)
        if held in left and len(left) < len(listed):
            break
        _set_film(camera, guide, film, 'SHOW')
    else:
        raise AssertionError(('no hidden film left the picker', listed))
    with guide.step(f'FILM SIMULATION no longer lists {film}'):
        assert now_held == held and left == [key for key in listed if key in set(left)], (film, listed, left)
    _set_film(camera, guide, film, 'SHOW')
    with guide.step(f'FILM SIMULATION lists {film} again'):
        assert _listed(camera) == (held, listed), film
    nav.close_page(camera)
    assert camera.focal_health().error == 0
