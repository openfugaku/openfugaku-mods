"""X-E4 2.01: IMAGE QUALITY SETTING > FILM SIMULATION in the Focal menu: every film the film-sims mod adds to the
picker (choice keys from 0x20, after the stock films) is selected and applied through the keypad; the first film is
restored. Each apply is checked in RAM: lib/films' chosen key (`film_choice_key`) and the active added film
(`film_sims_active`, 1 + its index, 0 for a stock film)."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xe4_201 import focal_nav as nav

ROW = 'FILM SIMULATION'
FIRST_ADDED_KEY = 0x20  # lib/films/three-film-choice FILM_BODY_FIRST; the stock films' keys are below it
ADDED = 3               # lib/films/xt4 XT4_FILM_COUNT


def _active(camera):
    return nav.mod_int(camera, 'film_choice_key'), nav.mod_int(camera, 'film_sims_active')


@walkthrough('Choose the added films on the X-E4', role='test')
def added_films(camera, guide):
    assert _active(camera) == (0, 0), _active(camera)
    nav.open_page(camera)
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
    assert [key for _, _, key in added] == [FIRST_ADDED_KEY + n for n in range(ADDED)], added
    assert all(label for _, label, _ in added) and len({label for _, label, _ in added}) == ADDED, added
    nav.move_choice(camera, original)
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the picker to close')
    original_label = nav.focused(camera)[1]
    applied = None
    for n, (index, label, key) in enumerate(added):
        opened = nav.open_picker(camera, ROW)
        # The picker opens on the film the mod holds: the previous apply took.
        assert applied is None or opened.picker_current == applied, (applied, opened.picker_current)
        nav.move_choice(camera, index)
        with guide.step(f'Choose FILM SIMULATION > {label}'):
            nav.apply_choice(camera, index)
        assert nav.focused(camera) == (ROW, label), nav.focused(camera)
        assert _active(camera) == (key, n + 1), (label, _active(camera))
        applied = index
    opened = nav.open_picker(camera, ROW)
    assert opened.picker_current == applied, (applied, opened.picker_current)
    with guide.step(f'Choose FILM SIMULATION > {original_label}'):
        nav.apply_choice(camera, original)
    assert nav.focused(camera) == (ROW, original_label), nav.focused(camera)
    assert _active(camera) == (0, 0), _active(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
