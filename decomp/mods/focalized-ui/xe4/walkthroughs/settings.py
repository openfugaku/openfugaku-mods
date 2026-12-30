"""X-E4 2.01: rows of the Focal menu whose screen follows from the setting's number.

- SET UP > USER SETTING > DATE/TIME: Focal's editor reads and stores stock's own date format.
- SET UP > SCREEN SET-UP > INFORMATION CONTRAST ADJ.: a picker of stock's own values, which stores the one chosen.
- IMAGE QUALITY SETTING > FILM SIMULATION: the picker draws its strip of film icons.

The offsets are where stock's store routine (0x010b6380) keeps each setting in bank 0 of its live settings
(0x01a4678c): UI_SETP_DATE_FORMAT 0x114 at +0x1ad and UI_SETP_INF_GUI_CONTRAST 0x370 at
+0x394."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xe4_201 import focal_nav as nav
from emulator.viewer.xt3_511 import focal_date_time as date_time

SET_UP = 'SET UP'
BANK = 0x01a4678c
DATE_FORMAT, CONTRAST = BANK + 0x1ad, BANK + 0x394
INFO_CONTRAST = 'INFORMATION CONTRAST ADJ.'


def _open_group(camera, group):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, group)


def _leave(camera):
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0, camera.focal_health()


@walkthrough('Set the date format in DATE/TIME on the X-E4', role='test')
def date_format(camera, guide):
    """Only the format: this body's emulated power controller has no clock counter, so no date is kept."""
    _open_group(camera, 'USER SETTING')
    depth = nav.state(camera).depth
    stored = lambda: camera.read(DATE_FORMAT, 1)[0]
    before = stored()
    shown = date_time.open_editor(camera, nav, depth)[date_time.FIELD_FORMAT]
    with guide.step(f'Open DATE/TIME, its date format {shown}'):
        assert shown, date_time.fields(camera, nav)
    date_time.step_field(camera, nav, date_time.FIELD_FORMAT, 1)
    chosen = date_time.fields(camera, nav)[date_time.FIELD_FORMAT]
    date_time.close_editor(camera, nav, 'menu_ok', depth)
    camera.wait_until(lambda: stored() != before, f'the camera to store the date format {chosen}')
    again = date_time.open_editor(camera, nav, depth)[date_time.FIELD_FORMAT]
    with guide.step(f'OK sets the date format {chosen}'):
        assert again == chosen != shown, (shown, chosen, again)
    date_time.step_field(camera, nav, date_time.FIELD_FORMAT, -1)
    date_time.close_editor(camera, nav, 'menu_ok', depth)
    camera.wait_until(lambda: stored() == before, f'the camera to store the date format {shown}')
    with guide.step(f'OK sets the date format back to {shown}'):
        pass
    _leave(camera)


@walkthrough('Choose INFORMATION CONTRAST ADJ. on the X-E4', role='test')
def info_contrast(camera, guide):
    _open_group(camera, 'SCREEN SET-UP')
    nav.open_picker(camera, INFO_CONTRAST)
    with guide.step(f'Press MENU/OK on {INFO_CONTRAST}'):
        choices = nav.picker_choices(camera)
        assert len(choices) == len(set(choices)) > 1, choices
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the picker to close')
    stored = lambda: camera.read(CONTRAST, 1)[0]
    shown, before = dict(nav.window(camera))[INFO_CONTRAST], stored()
    other = next(choice for choice in choices if choice != shown)
    nav.set_row(camera, INFO_CONTRAST, other)
    with guide.step(f'Choose {INFO_CONTRAST} > {other}'):
        assert stored() != before, stored()
    nav.set_row(camera, INFO_CONTRAST, shown)
    with guide.step(f'Choose {INFO_CONTRAST} > {shown}'):
        assert stored() == before, (stored(), before)
    _leave(camera)


@walkthrough('FILM SIMULATION shows its film strip on the X-E4', role='test')
def film_simulation(camera, guide):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'IMAGE QUALITY SETTING'))
    opened = nav.open_picker(camera, 'FILM SIMULATION')
    with guide.step('Press MENU/OK on FILM SIMULATION'):
        assert nav.local_int(camera, 'xt3_film') == 1 and opened.choices > 1, opened
    for key in ('down', 'up'):
        before = nav.state(camera).choice
        camera.press(key, until=lambda: nav.state(camera).choice != before, description='the next film')
        camera.wait_until(lambda: nav.state(camera).picker_current == nav.state(camera).choice,
                          'the focused film to apply')
        with guide.step(f'{key.upper()} applies the film under the focus'):
            assert nav.state(camera).apply_refused == opened.apply_refused, nav.state(camera)
    assert nav.state(camera).choice == opened.choice, (nav.state(camera), opened)
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the picker to close')
    _leave(camera)
