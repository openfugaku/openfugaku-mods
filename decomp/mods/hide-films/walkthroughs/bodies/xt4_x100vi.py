"""X-T4 2.12: SET UP > HIDE FILMS, a SHOW or HIDE row for each film, and the FILM SIMULATION list, which leaves the
hidden films out. Keys only, in the menu look the camera opens in.

Without a saved set, MONOCHROME and SEPIA start hidden (lib/films' starts_hidden) and every other row shown.
Every choice is checked in RAM: the row's list opens on its value, and the choice changes exactly that row's film IDs
in lib/films' hidden set (`FM_Films_list`)."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import tree_nav as nav
from tools.walkthroughs.films.visibility import body_rows, hidden_ids
from tools.walkthroughs.fixtures import card_files

SHOW, HIDE = 0, 1
CHOICES = ('SHOW', 'HIDE')
DEFAULT_HIDDEN = ('MONOCHROME', 'SEPIA')
FILM_ROW = 'FILM SIMULATION'


def _choose(camera, guide, row, choice):
    """Set the focused HIDE FILMS row, (label, ids, keys), to SHOW or HIDE and check the hidden set."""
    label, ids, _ = row
    before = hidden_ids(camera)
    was = HIDE if all(film in before for film in ids) else SHOW
    seen = nav.observed(camera)
    assert (nav.text(seen.focused_label), nav.text(seen.focused_value)) == (label, CHOICES[was]), (
        nav.text(seen.focused_label), nav.text(seen.focused_value), label, CHOICES[was])
    opened = nav.open_picker(camera, label)
    assert (opened.option_count, opened.option_index) == (len(CHOICES), was), (label, opened.option_index, was)
    with guide.step(f'Choose HIDE FILMS > {label} > {CHOICES[choice]}'):
        nav.apply_option(camera, choice, label)
    after = hidden_ids(camera)
    assert after ^ before == (set(ids) if choice != was else set()), (label, sorted(before), sorted(after))
    assert all(film in after for film in ids) == (choice == HIDE), (label, sorted(after))
    assert nav.text(nav.observed(camera).focused_value) == CHOICES[choice], label


def _to_page(camera, guide):
    with guide.step('Choose SET UP > HIDE FILMS'):
        nav.open_menu(camera)
        nav.rail_to(camera, 'SET UP', 'up')
        nav.find_label(camera, 'HIDE FILMS', 'up')
    nav.open_focused(camera, 'HIDE FILMS')


def _listed_films(camera, guide, title):
    """The choice keys FILM SIMULATION lists, and the film the camera is set to. Leaves the list open."""
    nav.open_menu(camera)
    nav.rail_to(camera, 'SHOOTING MENU')
    nav.find_label(camera, FILM_ROW)
    with guide.step(title):
        _, seen = nav.open_live(camera, FILM_ROW)
    keys = list(seen.option_keys[:seen.live_count])
    return keys, keys[seen.live_current]


@card_files(nav.DEFAULT_LOOK)
@walkthrough('Hide a film on the X-T4', role='test')
def hide_one_film(camera, guide):
    rows, hidden = body_rows(camera), hidden_ids(camera)
    start = [all(film in hidden for film in ids) for _, ids, _ in rows]
    assert [label for (label, _, _), shut in zip(rows, start) if shut] == list(DEFAULT_HIDDEN), (rows, hidden)
    _to_page(camera, guide)
    assert nav.observed(camera).row_count == len(rows), (nav.observed(camera).row_count, len(rows))
    # The second row: the first is the film the camera starts on, which the list keeps while it is set.
    row = rows[1]
    nav.find_label(camera, row[0])
    _choose(camera, guide, row, HIDE)
    nav.close_menu(camera)
    keys, held = _listed_films(camera, guide, f'{FILM_ROW} leaves out {row[0]} and the films hidden by default')
    listed = lambda entry: any(key in keys for key in entry[2])
    assert held not in row[2], (held, row)
    # A group's films (ACROS's, MONOCHROME's) can sit in the group's own list, so only a row with one key is asked.
    assert not listed(row), (row, [hex(key) for key in keys])
    for entry, shut in zip(rows, start):
        if entry is not row and len(entry[2]) == 1:
            assert listed(entry) == (not shut), (entry, shut, [hex(key) for key in keys])
    nav.close_menu(camera)
    assert camera.focal_health().error == 0


@card_files(nav.DEFAULT_LOOK)
@walkthrough('Hide and show every film on the X-T4', role='test')
def hide_films_rows(camera, guide):
    """Every row to its other value and back: MONOCHROME and SEPIA to SHOW first, so one film always stays shown."""
    rows, hidden = body_rows(camera), hidden_ids(camera)
    _to_page(camera, guide)
    for turn, row in enumerate(rows):
        if turn:
            nav.find_label(camera, row[0])
        shut = all(film in hidden for film in row[1])
        for choice in ((SHOW, HIDE) if shut else (HIDE, SHOW)):
            _choose(camera, guide, row, choice)
    assert hidden_ids(camera) == hidden, (sorted(hidden), sorted(hidden_ids(camera)))
    nav.close_menu(camera)
    assert camera.focal_health().error == 0
