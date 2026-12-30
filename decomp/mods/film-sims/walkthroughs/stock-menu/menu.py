"""X-T4 2.12: IMAGE QUALITY SETTING > FILM SIMULATION in the Focal menu: every film the film-sims mod adds to the
picker (choice keys from 0x20, lib/films/three-film-choice FILM_BODY_FIRST) is selected and applied through the keypad; the
first film is restored. The X-T3 guide's steps, and each apply is checked in RAM: lib/films' chosen key
(`film_choice_key`) and the active added film (`film_sims_active`, 1 + its index, 0 for a stock film), which the film
processing sets when it next builds the live view.

The X-T3's FILM ICONS guide is not run here: its packs and picker icon records are the X-T3's
(lib/films/icon-choice/xt3-511)."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav

FIRST_ADDED_KEY = 0x20  # film-sims' added-film choice keys; the stock films' keys are below it


@walkthrough('Choose the added films on the X-T4', role='test')
def added_films(camera, guide):
    held = lambda: (camera.mod_value('film_choice_key'), camera.mod_value('film_sims_active'))
    assert held() == (0, 0), held()
    nav.open_page(camera)
    opened = nav.open_picker(camera, 'FILM SIMULATION')
    original, count = opened.picker_current, opened.choices
    # The added films end the list: read them from the last choice back to the first stock one.
    added = []
    for index in range(count - 1, -1, -1):
        nav.move_choice(camera, index)
        key = nav.state(camera).choice_key
        if key < FIRST_ADDED_KEY:
            break
        added.append((index, nav.choice_label(camera), key))
    assert added, 'the picker lists no film the film-sims mod adds'
    added.reverse()
    assert len({label for _, label, _ in added}) == len(added), added
    nav.move_choice(camera, original)
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the picker to close')
    original_label = nav.focused(camera)[1]
    applied = None
    for index, label, key in added:
        opened = nav.open_picker(camera, 'FILM SIMULATION')
        # The picker opens on the film the mod holds: the previous apply took.
        assert applied is None or opened.picker_current == applied[0], (applied, opened.picker_current)
        nav.move_choice(camera, index)
        with guide.step(f'Choose FILM SIMULATION > {label}'):
            nav.apply_choice(camera, index)
        assert nav.focused(camera) == ('FILM SIMULATION', label), nav.focused(camera)
        camera.wait_until(lambda: held() == (key, key - FIRST_ADDED_KEY + 1), f'the film processing to load {label}')
        applied = (index, label)
    opened = nav.open_picker(camera, 'FILM SIMULATION')
    assert opened.picker_current == applied[0], (applied, opened.picker_current)
    with guide.step(f'Choose FILM SIMULATION > {original_label}'):
        nav.apply_choice(camera, original)
    assert nav.focused(camera) == ('FILM SIMULATION', original_label), nav.focused(camera)
    camera.wait_until(lambda: held() == (0, 0), f'the film processing to load {original_label}')
    nav.close_page(camera)
    assert camera.focal_health().error == 0
