"""X-E4 2.01: SET UP > HIDE FILMS in the Focal menu: every film row set to HIDE and back to SHOW."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xe4_201 import focal_nav as nav

WORDS = 8  # the hidden set of lib/films, the first field of FM_Films_list


@walkthrough('Hide and show every film on the X-E4', role='test')
def hide_films_rows(camera, guide):
    hidden = lambda: struct.unpack(f'<{WORDS}I', camera.read(camera.mod_address('FM_Films_list'), 4 * WORDS))
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'HIDE FILMS')
    films = nav.row_labels(camera)
    assert len(films) >= 2 and all(films), films
    shown = hidden()
    for turn, film in enumerate(films):
        nav.goto_row(camera, film)
        first = dict(nav.window(camera))[film]
        assert first in ('SHOW', 'HIDE'), (film, nav.window(camera))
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
    nav.close_page(camera)
    assert camera.focal_health().error == 0
