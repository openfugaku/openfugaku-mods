"""X-S10 3.11: AF/MF SETTING > FACE/EYE DETECTION SETTING in the Focal menu, with face detection on and off.

The setting's page has two rows. FACE DETECTION ON opens the eye list (EYE OFF, EYE AUTO, RIGHT and LEFT EYE PRIORITY)
and shows the icon of the stored eye choice; OFF turns detection off. Stock's row FACE DETECTION ON keeps that icon
while detection is off, and the tab's row shows the icon while it is on and OFF while it is off (stock boot of this
emulator, dial M). Stock's getter answers the eye setting with EYE OFF while detection is off, unless stock's own menu
is open, so the Focal row drew EYE OFF for every stored choice.

The guide stores each eye choice, turns detection off and compares the pixels of the row's value: the same icon as
with detection on, another one for each choice. The bytes are stock's, live settings bank +0x414 to +0x417."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import movie_recording_inputs

from emulator.viewer.xs10_311 import focal_nav as nav

menu = import_module('decomp.mods.focalized-ui.xs10.walkthroughs.menu')
film_row = import_module('decomp.mods.focalized-ui.xs10.walkthroughs.film_row')

TAB, ROW = 'AF/MF SETTING', 'FACE/EYE DETECTION SETTING'
ON_ROW, OFF_ROW = 0, 1
ON, OFF = 1, 0                          # the face detection byte
EYES = {'EYE OFF': 3, 'EYE AUTO': 0, 'RIGHT EYE PRIORITY': 1, 'LEFT EYE PRIORITY': 2}


def _to(camera, row):
    while nav.state(camera).row != row:
        before = nav.state(camera).row
        camera.press('down' if before < row else 'up', until=lambda: nav.state(camera).row != before,
                     description='the next row')


def _open(camera):
    nav.goto_row(camera, ROW)
    camera.press('menu_ok', until=lambda: nav.state(camera).depth == 1, description='the two rows of the setting')


def _close(camera):
    camera.press('back', until=lambda: nav.state(camera).depth == 0, description='the tab')
    nav.goto_row(camera, ROW)


def _rows(camera, guide, face_byte, eye_byte):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, TAB))
    on, off, tab_on, tab_off = {}, {}, {}, {}

    def stored():
        return camera.read(face_byte, 1)[0], camera.read(eye_byte, 1)[0]

    for eye, key in EYES.items():
        _open(camera)
        _to(camera, ON_ROW)
        camera.press('menu_ok', until=lambda: nav.state(camera).picker, description='the eye list')
        for _ in range(nav.state(camera).choices):
            before = nav.state(camera)
            if before.choice_key == key:
                break
            # The list opens on the stored choice: from it down to the end, then from the top.
            camera.press('down', until=lambda: nav.state(camera).choice != before.choice, description='the next choice')
        assert nav.state(camera).choice_key == key, (eye, hex(nav.state(camera).choice_key))
        nav.apply_choice(camera, nav.state(camera).choice)
        camera.wait_until(lambda: stored() == (ON, key), f'the camera to hold {eye}')
        _to(camera, ON_ROW)
        with guide.step(f'FACE DETECTION ON with {eye}'):
            on[eye] = film_row._badge(camera)
        _close(camera)
        with guide.step(f'{ROW} with detection on and {eye}'):
            tab_on[eye] = film_row._badge(camera)
        _open(camera)
        _to(camera, OFF_ROW)
        camera.press('menu_ok', until=lambda: stored() == (OFF, key), description='face detection off')
        if nav.state(camera).depth == 0:
            _open(camera)
        _to(camera, ON_ROW)
        with guide.step(f'Detection off: FACE DETECTION ON keeps {eye}'):
            off[eye] = film_row._badge(camera)
        _close(camera)
        with guide.step(f'{ROW} with detection off'):
            tab_off[eye] = film_row._badge(camera)
        assert stored() == (OFF, key), stored()
    assert {eye for eye in EYES if off[eye] != on[eye]} == set()
    assert all(film_row._ink(value) for value in [*on.values(), *tab_on.values(), *tab_off.values()])
    assert len(set(on.values())) == len(set(tab_on.values())) == len(EYES)
    assert len(set(tab_off.values())) == 1 and not set(tab_off.values()) & set(tab_on.values())
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('FACE DETECTION ON keeps the eye choice while detection is off on the X-S10', role='test')
def eye_choice_still(camera, guide):
    camera.set_mode_dial('M')
    _rows(camera, guide, menu.BANK + 0x414, menu.BANK + 0x416)


@movie_recording_inputs
@walkthrough('FACE DETECTION ON keeps the movie eye choice while detection is off on the X-S10', role='test')
def eye_choice_movie(camera, guide):
    camera.set_mode_dial('F')
    _rows(camera, guide, menu.BANK + 0x415, menu.BANK + 0x417)
