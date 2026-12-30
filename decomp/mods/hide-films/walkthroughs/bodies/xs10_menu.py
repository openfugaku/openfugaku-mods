"""X-S10 3.11: SET UP > HIDE FILMS in the Focal menu: every film row set to its other value and back.

SET UP is a tab of the X-S10's Focal page, as on the X-T3, and HIDE FILMS is a group in it (after CONNECTION
SETTING). The state it checks is lib/films': the body's rows (`film_rows_of_body`) and the hidden set.

The group lists every row of the body, in order: the 12 stock rows (PROVIA/STANDARD to SEPIA) and the 4 films
film-sims adds (NOSTALGIC Neg., REALA ACE, Neutral, Positive Film), as the stock menu's guide expects (the image
holds film-sims), then LEICA X, the built-in film of card-films (the guides' SD card holds no film files).
The page is laid out before the SD card is read, so the added rows must not depend on what the SD card holds.

Without a saved set, MONOCHROME and SEPIA start hidden (lib/films' defaults) and every other row shown.
Each row in turn is set to its other value and back, so the rule that one film stays shown never refuses a choice.
Each commit is checked in RAM as the choice's illustrated postcondition (`camera.verify_option`): the row shows the
value, and the hidden set changed by exactly that row's film IDs, which are hidden only under HIDE. The set ends as
it began. The build reserves a row for each SD card film too (FM_FILM_LISTS_ROWS), so `hide_films_card_rows` starts
with as many film files as the SD card may hold beside LEICA X: nine, in file number order, then LEICA X (213). It sets
those ten rows to HIDE and back. The files are variants of card-films' own test film 202MUTED.JSN.

`hidden_films_not_listed` checks the effect: the films the I.Q. > FILM SIMULATION picker lists, by their picker keys.
The reference is the stock record of the focalized-ui guide (`STOCK_FILMS`: the films stock's own FILM SIMULATION
screens list on a boot without FujiMod), plus the 4 added films and LEICA X, the built-in card film. At the start the picker lists all of them but the
MONOCHROME films and SEPIA. With Velvia and REALA ACE hidden and SEPIA shown it lists the same films without the two
and with SEPIA, in the same order."""
import json
from importlib import import_module
from pathlib import Path

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav
from tools.walkthroughs.films import visibility
from tools.walkthroughs.fixtures import card_files

stock = import_module('decomp.mods.focalized-ui.xs10.walkthroughs.menu')
keep = import_module('decomp.mods.film-sims.walkthroughs.focal-keypad.keep')

CHOICES = ('SHOW', 'HIDE')
LEICA_X = 213       # its film ID, the file number of card-films' built-in document
MUTED = json.loads((Path(__file__).resolve().parents[3]
                    / 'card-films/tests/fixtures/authored/202MUTED.JSN').read_bytes())
CARD_FILMS = {number: f'Test {number}' for number in range(201, 210)}       # file number: name
CARD_FILES = {f'FUJIMOD/FILMS/{number}FILM.JSN': json.dumps(dict(MUTED, name=name)).encode()
              for number, name in CARD_FILMS.items()}


def _rows(camera, card_films=()):
    """(label, film IDs) of each row: the body's films, the SD card's, then card-films' built-in one."""
    cards = [*card_films, LEICA_X]
    camera.wait_until(lambda: set(cards) <= set(visibility.installed_ids(camera)), 'the card films to join the films',
                      seconds=20)
    names = {**CARD_FILMS, LEICA_X: 'LEICA X'}
    return [(label, set(ids)) for label, ids, _ in visibility.body_rows(camera)] + [
        (names[number], {number}) for number in cards]


@walkthrough('Hide and show every film on the X-S10', role='test')
def hide_films_rows(camera, guide):
    _flip_rows(camera, guide, _rows(camera))


@card_files(CARD_FILES)
@walkthrough('Hide and show every SD card film on the X-S10', role='test')
def hide_films_card_rows(camera, guide):
    rows = _rows(camera, CARD_FILMS)
    _flip_rows(camera, guide, rows, first_row=len(rows) - len(CARD_FILMS) - 1)


def _flip_rows(camera, guide, rows, first_row=0):
    """HIDE FILMS lists `rows`; each from `first_row` on is set to its other value and back."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'HIDE FILMS')
    films = nav.row_labels(camera)
    labels = [label for label, _ in rows]
    assert films == labels, ('the group lists', films, 'the body has', labels,
                             'missing', [label for label in labels if label not in films])
    start = visibility.hidden_ids(camera)
    for turn, film in enumerate(films[first_row:], first_row):
        nav.goto_row(camera, film)
        first = dict(nav.window(camera))[film]
        assert first in CHOICES, (film, nav.window(camera))
        flipped = CHOICES[1 - CHOICES.index(first)]
        nav.open_picker(camera, film)
        item = nav.picker_item(camera)
        assert item and item.startswith('hide_films'), (film, item, 'the picker is no HIDE FILMS row of the mod')
        label, ids = rows[turn]     # the page lists the body's rows in order
        assert label == film and ids, (film, item, label, ids)
        if turn == first_row:
            assert nav.picker_choices(camera) == list(CHOICES), film
        before = visibility.hidden_ids(camera)
        assert all(film_id in before for film_id in ids) == (first == 'HIDE'), (film, sorted(before))
        with guide.step(f'Choose HIDE FILMS > {film} > {flipped}'):
            nav.apply_choice(camera, CHOICES.index(flipped))

        def changed(camera, guide, film=film, ids=ids, before=before, flipped=flipped):
            with guide.step(f'View HIDE FILMS > {film} > {flipped}'):
                assert dict(nav.window(camera))[film] == flipped, (film, nav.window(camera))
                after = visibility.hidden_ids(camera)
                assert after ^ before == ids, (film, sorted(before), sorted(after))
                assert all(film_id in after for film_id in ids) == (flipped == 'HIDE'), (film, sorted(after))
        camera.verify_option(item, CHOICES.index(flipped), changed)
        nav.open_picker(camera, film)
        with guide.step(f'Choose HIDE FILMS > {film} > {first}'):
            nav.apply_choice(camera, CHOICES.index(first))

        def restored(camera, guide, film=film, before=before, first=first):
            with guide.step(f'View HIDE FILMS > {film} > {first}'):
                assert dict(nav.window(camera))[film] == first, (film, nav.window(camera))
                assert visibility.hidden_ids(camera) == before, (film, sorted(before), sorted(visibility.hidden_ids(camera)))
        camera.verify_option(item, CHOICES.index(first), restored)
    assert visibility.hidden_ids(camera) == start, (sorted(start), sorted(visibility.hidden_ids(camera)))
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


def _listed(camera):
    """The picker keys the FILM SIMULATION picker lists, in order, by moving the focus over every film. The focus
    applies a film, so it ends on the film the picker opened on, taken with MENU/OK."""
    opened = keep._film_picker(camera)
    keys = []
    for index in range(opened.choices):
        nav.move_choice(camera, index)
        keys.append(nav.state(camera).choice_key)
    nav.apply_choice(camera, opened.picker_current)
    nav.close_page(camera)
    return keys


@walkthrough('Hidden films leave the FILM SIMULATION picker on the X-S10', role='test')
def hidden_films_not_listed(camera, guide):
    monochrome = set(stock.STOCK_FILTER_BYTES[0x2f1])
    every = set(stock.STOCK_FILMS) | set(range(keep.FIRST_ADDED, stock.FIRST_CARD_FILM + 1))
    before = _listed(camera)
    with guide.step(f'FILM SIMULATION lists {len(before)} films: all but the MONOCHROME films and SEPIA'):
        assert len(set(before)) == len(before), before
        assert set(before) == every - monochrome - {stock.SEPIA}, [hex(key) for key in before]
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'HIDE FILMS')
    for film, value in (('Velvia/VIVID', 'HIDE'), ('SEPIA', 'SHOW'), ('REALA ACE', 'HIDE')):
        nav.choose_label(camera, film, value)
        nav.wait_row_shows(camera, film, value)
        with guide.step(f'Choose HIDE FILMS > {film} > {value}'):
            pass
    nav.leave_group(camera)
    nav.close_page(camera)
    after = _listed(camera)
    with guide.step('FILM SIMULATION lists SEPIA, and no Velvia and no REALA ACE'):
        assert set(after) == set(before) - {keep.VELVIA, keep.REALA} | {stock.SEPIA}, [hex(key) for key in after]
        assert [key for key in after if key != stock.SEPIA] == [
            key for key in before if key not in (keep.VELVIA, keep.REALA)], [hex(key) for key in after]
    assert camera.focal_health().error == 0, camera.focal_health()
