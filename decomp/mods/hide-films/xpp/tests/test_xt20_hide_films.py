"""HIDE FILMS on the X-T20 graph board hides and shows a stock film,
an added film (film-sims) and an SD card film (card-films) from
the FILM SIMULATION picker, the Fn chooser and the Q list; a hidden film that is the setting's
current film keeps its row; the hidden set is saved to FUJIMOD/SETTINGS.JSN and restored at the
next boot. One boot, then a second boot with the saved card.

Emulator evidence only. Needs FUJIMOD_SMAPH_CPU=1."""
import pytest

from decomp.mods.hide_films.xpp.tests import hide_camera as H

pytestmark = pytest.mark.timeout(2400, method='thread')


def _skip():
    reason = H.available()
    if reason:
        pytest.skip(reason)


def _boot(tmp_path_factory, tag, card_files):
    _skip()
    cam = H.boot(tmp_path_factory, card_files)
    for _ in range(20):
        if cam.word(cam.symbols['film_card_count']) == 1:
            return cam
        cam.run(100_000_000)
    assert cam.word(cam.symbols['film_card_count']) == 1, 'the card film did not load'


CARD_FILM_BYTES = (H.MODS / 'card-films' / 'tests' / 'fixtures' / '205CNFRG.JSN').read_bytes()
CARD_FILES = {H.CARD_FILM: CARD_FILM_BYTES}


@pytest.mark.requires_mod_image
def test_hide_films_page_hides_films_and_is_restored(tmp_path_factory):
    camera = _boot(tmp_path_factory, 'xt20-hide-films', CARD_FILES)
    classic_index = H.BUILTIN_LABELS.index('CLASSIC Neg.')
    classic_key, classic_id = H.BUILTIN_KEYS[classic_index], H.BUILTIN_IDS[classic_index]
    eterna_key = H.BUILTIN_KEYS[H.BUILTIN_LABELS.index('ETERNA')]
    # A fresh document leaves the X-T20's native Monochrome group and Sepia
    # visible. The Q list is stock's flattened variant of the same choices.
    assert H.wait(camera, lambda: H.hidden_ids(camera) == []), H.hidden_ids(camera)
    assert camera.word(camera.symbols['film_card_count']) == 1
    expected = [0, 3, 1, 0xe, 0xd, 0xc, 0xf, 7, 5] + H.BUILTIN_KEYS + [H.CARD_FIRST]
    assert H.wait(camera, lambda: H.binding_rows(camera, 'xpp_stock_film_menu_rows') == expected), \
        H.binding_rows(camera, 'xpp_stock_film_menu_rows')
    assert H.binding_rows(camera, 'xpp_stock_film_fn_rows') == expected
    assert H.binding_rows(camera, 'xpp_stock_film_quick_rows') == (
        expected[:6] + [16, 18, 17, 19, 8, 10, 9, 11] + expected[8:])
    rows = H.open_film_picker(camera)
    assert rows == expected
    H.move_to(camera, rows.index(7))
    H.step(camera, 'RIGHT')
    assert H.table_rows(camera) == [8, 10, 9, 11]
    camera.run(120_000_000)
    camera.save(camera.root / 'monochrome-filters.png')
    H.step(camera, 'DISP_B')
    assert H.table_rows(camera) == expected
    H.move_to(camera, expected.index(5))
    camera.run(120_000_000)
    camera.save(camera.root / 'sepia.png')
    H.leave_menu(camera)

    # Every stock and added film row, followed by the loaded SD card films.
    keys = H.open_hide_page(camera)
    camera.run(300_000_000)
    camera.save(camera.root / 'hide-films.png')
    assert len(keys) == len(H.FILM_LABELS) + 1, keys
    assert len(set(keys)) == len(keys)
    assert H.table_rows(camera) == keys
    H.leave_menu(camera)
    camera.run(200_000_000)

    # Pick the added film, so the hiding of the current film can be checked.
    H.select_film(camera, classic_key)
    assert camera.word(camera.symbols['film_choice_key']) == classic_key
    assert H.stored_film(camera) == [0, 0, 0]

    # Hide a stock film, the current added film and the card film.
    keys = H.open_hide_page(camera)
    H.set_page_row(camera, 'Velvia', hidden=True)
    assert H.hidden_ids(camera) == [3]
    H.set_page_row(camera, 'MONOCHROME', hidden=True)
    H.set_page_row(camera, 'SEPIA', hidden=True)
    assert H.hidden_ids(camera) == [3, 5, 7, 8, 9, 10]
    H.set_page_row(camera, 'CLASSIC Neg.', hidden=True)
    assert classic_id in H.hidden_ids(camera)
    H.set_page_row(camera, 'WARM CHROME', hidden=True)
    warm_id = H.BUILTIN_IDS[H.BUILTIN_LABELS.index('WARM CHROME')]
    warm_key = H.BUILTIN_KEYS[H.BUILTIN_LABELS.index('WARM CHROME')]
    assert warm_id in H.hidden_ids(camera)
    # The loaded SD card film has a row after the stock and added films.
    H.set_page_row(camera, len(H.FILM_LABELS), hidden=True)
    assert 205 in H.hidden_ids(camera)
    H.leave_menu(camera)
    camera.run(300_000_000)

    # The three lists lost the hidden keys, except the current film (CLASSIC Neg.) on the I.Q.
    # picker: the reader searches the open list for the setting's key.
    filtered = [0, 1, 0xe, 0xd, 0xc, 0xf] + [key for key in H.BUILTIN_KEYS if key != warm_key]
    assert H.binding_rows(camera, 'xpp_stock_film_menu_rows') == filtered
    assert H.binding_rows(camera, 'xpp_stock_film_fn_rows') == filtered
    assert H.CARD_FIRST not in H.binding_rows(camera, 'xpp_stock_film_quick_rows')
    assert 3 not in H.binding_rows(camera, 'xpp_stock_film_quick_rows')

    # The picker itself: Velvia is gone, the current CLASSIC Neg. stays.
    rows = H.open_film_picker(camera)
    assert 3 not in rows and H.CARD_FIRST not in rows
    assert classic_key in rows
    H.leave_menu(camera)
    camera.run(200_000_000)

    # The saved document holds the hidden set; the stock film stays PROVIA.
    document = H.settings_document(camera)
    assert document is not None, 'no FUJIMOD/SETTINGS.JSN was saved'
    assert document['films']['hidden'] == [3, 5, 7, 8, 9, 10, classic_id, warm_id, 205], document
    assert H.stored_film(camera) == [0, 0, 0]

    # Another film: the hidden CLASSIC Neg. leaves the picker, and the stored film is the new one.
    H.select_film(camera, eterna_key)
    rows = H.open_film_picker(camera)
    assert classic_key not in rows and eterna_key in rows and 3 not in rows and H.CARD_FIRST not in rows
    H.leave_menu(camera)
    camera.run(200_000_000)
    assert H.stored_film(camera) == [0, 0, 0]
    saved = H.settings_bytes(camera)
    assert saved is not None
    camera.board.close()

    # A fresh boot with that card: the hidden set comes back, the page shows it.
    camera = _boot(tmp_path_factory, 'xt20-hide-films-reboot', {H.CARD_FILM: CARD_FILM_BYTES,
                                                              'FUJIMOD/SETTINGS.JSN': saved})
    assert H.wait(camera, lambda: H.hidden_ids(camera) == [3, 5, 7, 8, 9, 10, classic_id, warm_id, 205]), H.hidden_ids(camera)
    assert H.wait(camera, lambda: eterna_key in H.binding_rows(camera, 'xpp_stock_film_menu_rows') and
                 classic_key not in H.binding_rows(camera, 'xpp_stock_film_menu_rows'))
    rows = H.binding_rows(camera, 'xpp_stock_film_menu_rows')
    assert 3 not in rows and H.CARD_FIRST not in rows and classic_key not in rows, rows
    assert eterna_key in rows, rows
    keys = H.open_hide_page(camera)
    assert len(keys) == len(H.FILM_LABELS) + 1
    # Restore every film hidden through the page, including the seventh built-in.
    H.set_page_row(camera, 'Velvia', hidden=False)
    H.set_page_row(camera, 'CLASSIC Neg.', hidden=False)
    H.set_page_row(camera, 'WARM CHROME', hidden=False)
    H.set_page_row(camera, len(H.FILM_LABELS), hidden=False)
    H.leave_menu(camera)
    assert H.wait(camera, lambda: H.hidden_ids(camera) == [5, 7, 8, 9, 10])
    rows = H.open_film_picker(camera)
    assert 3 in rows and classic_key in rows and warm_key in rows and H.CARD_FIRST in rows, rows
    H.leave_menu(camera)
    assert H.settings_document(camera)['films']['hidden'] == [5, 7, 8, 9, 10]
    camera.board.close()
