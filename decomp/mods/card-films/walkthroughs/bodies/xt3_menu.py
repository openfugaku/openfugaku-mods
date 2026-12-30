"""X-T3 5.11: IMAGE QUALITY SETTING > FILM SIMULATION in the Focal menu: every card film the loader publishes after the
added films (choice keys from 0x25) is selected and applied through the keypad, LEICA X (the built-in) and the two film
files of the card among them; the first film is restored. SET UP > FUJIMOD SET-UP > HIDE FEATURES > CARD FILMS (HIDE,
SHOW) takes the card rows out of the picker and brings them back."""
from pathlib import Path

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from emulator.viewer.xt3_511 import focal_nav as nav

FIXTURES = Path(__file__).resolve().parents[2] / 'tests' / 'fixtures'
CARD_FIRST = 0x25                   # the first card film key: after the stock keys and the five added films
SET_UP = 5
# Loaded in file-number order: the card's 205 and 212, then the built-in LEICA X (213).
LOADED_IDS = (205, 212, 213)
FILES = {f'FUJIMOD/FILMS/{name}': (FIXTURES / name).read_bytes() for name in ('205CNFRG.JSN', '212CNCV3.JSN')}


def _card_rows(camera):
    """(index, caption, key) of each card film of the open FILM SIMULATION picker, list order."""
    rows = []
    for index in range(nav.state(camera).choices - 1, -1, -1):
        nav.move_choice(camera, index)
        key = nav.state(camera).choice_key
        if key < CARD_FIRST:
            break
        rows.append((index, nav.choice_label(camera), key))
    rows.reverse()
    return rows


def _loaded(camera):
    camera.wait_until(lambda: nav.mod_int(camera, 'film_card_shown') == len(LOADED_IDS)
                      and nav.mod_int(camera, 'film_card_count') == len(LOADED_IDS), 'the card films to load')


@card_files(FILES)
@walkthrough('Choose the card films on the X-T3', role='test')
def card_film_choices(camera, guide):
    _loaded(camera)
    nav.open_page(camera)
    opened = nav.open_picker(camera, 'FILM SIMULATION')
    original = opened.picker_current
    rows = _card_rows(camera)
    assert [key for _, _, key in rows] == [CARD_FIRST + n for n in range(len(LOADED_IDS))], rows
    assert len({label for _, label, _ in rows}) == len(rows) and all(rows), rows
    nav.move_choice(camera, original)
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the picker to close')
    original_label = nav.focused(camera)[1]
    for (index, label, key), identity in zip(rows, LOADED_IDS):
        nav.open_picker(camera, 'FILM SIMULATION')
        nav.move_choice(camera, index)
        with guide.step(f'Choose FILM SIMULATION > {label}'):
            nav.apply_choice(camera, index)
        assert nav.focused(camera) == ('FILM SIMULATION', label), nav.focused(camera)
        assert nav.mod_int(camera, 'film_choice_key') == key, (label, nav.mod_int(camera, 'film_choice_key'), key)
        assert nav.local_int(camera, 'selected_card_id') == identity, (label, identity)
    nav.open_picker(camera, 'FILM SIMULATION')
    with guide.step(f'Choose FILM SIMULATION > {original_label}'):
        nav.apply_choice(camera, original)
    assert nav.focused(camera) == ('FILM SIMULATION', original_label), nav.focused(camera)
    assert nav.mod_int(camera, 'film_choice_key') == 0 and nav.local_int(camera, 'selected_card_id') == 0
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@card_files(FILES)
@walkthrough('Hide and show CARD FILMS on the X-T3', role='test')
def card_films_feature(camera, guide):
    _loaded(camera)
    nav.open_page(camera)
    nav.rail_to(camera, SET_UP)
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    nav.enter_group(camera, 'HIDE FEATURES')
    assert dict(nav.window(camera))['CARD FILMS'] == 'SHOW', nav.window(camera)
    nav.choose_label(camera, 'CARD FILMS', 'HIDE')
    with guide.step('Choose HIDE FEATURES > CARD FILMS > HIDE'):
        pass
    assert dict(nav.window(camera))['CARD FILMS'] == 'HIDE', nav.window(camera)
    camera.wait_until(lambda: nav.mod_int(camera, 'film_card_shown') == 0, 'the card films to leave the picker')
    assert nav.mod_int(camera, 'film_cards_enabled') == 0
    nav.choose_label(camera, 'CARD FILMS', 'SHOW')
    with guide.step('Choose HIDE FEATURES > CARD FILMS > SHOW'):
        pass
    assert dict(nav.window(camera))['CARD FILMS'] == 'SHOW', nav.window(camera)
    camera.wait_until(lambda: nav.mod_int(camera, 'film_card_shown') == len(LOADED_IDS), 'the card films to return')
    assert nav.mod_int(camera, 'film_cards_enabled') == 1
    nav.leave_group(camera)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
