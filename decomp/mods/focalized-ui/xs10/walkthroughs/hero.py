"""X-S10 3.11: the release's Focalized UI flow (tools/walkthroughs/release-heroes.json): a list and its choices, FILM
SIMULATION's live picker, the tab rail, a group and the TONE CURVE editor. The guides carry the shared guides' names
(../../walkthroughs/hero.py), which show the sectioned menu this body does not link. Keys only; the menu's state is read
from what it publishes."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav
from tools.walkthroughs.heroes import scenario

tone = import_module('decomp.mods.tone-curve.xs10.walkthroughs.focal')
IMAGE_QUALITY, SET_UP = 'IMAGE QUALITY SETTING', 'SET UP'
NOISE_REDUCTION, FILM_SIMULATION = 'HIGH ISO NR', 'FILM SIMULATION'
SCREEN_SET_UP, GUIDELINE = 'SCREEN SET-UP', 'FRAMING GUIDELINE'


@walkthrough('Focalized UI shooting settings on the X-S10', role='test', feature='focalized_ui')
def focalized_ui_shooting(camera, guide):
    if camera.control_position('mode_dial') != tone.MODE_DIAL:
        camera.set_mode_dial(tone.MODE_DIAL)
    with scenario(guide, 'focalized-list-and-popup'):
        with guide.step(f'Press MENU/OK to open the {IMAGE_QUALITY} list'):
            nav.open_page(camera)
            nav.rail_to(camera, nav.tab_index(camera, IMAGE_QUALITY))
        # Two of the camera's own steps: the ones noise-reduction adds keep stock's value (its own guides read them).
        choices = nav.walk_picker(camera, guide, NOISE_REDUCTION, only={0, 1})
        assert len(choices) > 2, choices
        with guide.step(f'Press MENU/OK to open {FILM_SIMULATION}'):
            opened = nav.open_picker(camera, FILM_SIMULATION)
            held = opened.value
        with guide.step('Press BACK to return to the list'):
            camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the film list to close')
            assert nav.focused(camera)[0] == FILM_SIMULATION and nav.state(camera).value == held, nav.focused(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('Focalized UI setup and tone on the X-S10', role='test', feature='focalized_ui')
def focalized_ui_setup(camera, guide):
    if camera.control_position('mode_dial') != tone.MODE_DIAL:
        camera.set_mode_dial(tone.MODE_DIAL)
    with scenario(guide, 'focalized-tabs-and-editor'):
        with guide.step(f'Press MENU/OK to open the {IMAGE_QUALITY} list'):
            nav.open_page(camera)
            nav.rail_to(camera, nav.tab_index(camera, IMAGE_QUALITY))
        with guide.step(f'Choose {tone.ROW}'):
            nav.goto_row(camera, tone.ROW)
        opened = tone._open_editor(camera, guide)
        assert (opened['selected'], camera.page_kind()) == (0, 'editor'), (opened, camera.page_kind())
        original = tone._value(opened, 0)
        for key, value, title in (('up', original + 1, 'Press UP, then MENU/OK: HIGHLIGHT is half a step higher'),
                                  ('down', original, 'Press DOWN, then MENU/OK: HIGHLIGHT is as before')):
            if not tone._editor(camera)['open']:
                tone._open_editor(camera, guide)
            with guide.step(title):
                camera.press(key, until=lambda: tone._value(tone._editor(camera), 0) == value, description='HIGHLIGHT')
                camera.press('menu_ok', until=lambda: not tone._editor(camera)['open'], description='the editor to close')
                assert tone._value(tone._editor(camera), 0) == value, tone._editor(camera)

        with guide.step(f'Press LEFT, then choose the {SET_UP} tab'):
            nav.rail_to(camera, nav.tab_index(camera, SET_UP))
            assert nav.tab_titles(camera)[nav.state(camera).tab] == SET_UP
        with guide.step(f'Choose {SCREEN_SET_UP}'):
            nav.enter_group(camera, SCREEN_SET_UP)
        assert len(nav.walk_picker(camera, guide, GUIDELINE)) >= 2
        with guide.step(f'Return to {SET_UP}'):
            nav.leave_group(camera)
            assert nav.focused(camera)[0] == SCREEN_SET_UP, nav.focused(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
