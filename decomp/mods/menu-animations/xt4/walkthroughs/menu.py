"""X-T4 2.12: SET UP > SCREEN SET-UP > MENU ANIMATIONS in the Focal menu, OFF and ON through the keypad.

The row, its list and its effect are the X-S10 3.11's (menu-animations/xs10/walkthroughs/animations.py). Only the start
differs: the X-T4 starts OFF (tests/test_release_default.py STARTS_OFF), so the guide also ends on OFF."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav

SET_UP, SCREEN_SET_UP, ROW = 'SET UP', 'SCREEN SET-UP', 'MENU ANIMATIONS'


@walkthrough('Choose MENU ANIMATIONS on the X-T4', role='test')
def animations_row(camera, guide):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, SCREEN_SET_UP)
    nav.goto_row(camera, ROW)
    assert nav.focused(camera) == (ROW, 'OFF'), nav.focused(camera)
    choices = nav.walk_picker(camera, guide, ROW, lambda: nav.mod_int(camera, 'menu_animations_enabled'),
                              {'OFF': 0, 'ON': 1})
    assert sorted(choices) == ['OFF', 'ON'], choices
    assert nav.focused(camera) == (ROW, 'OFF'), nav.focused(camera)
    assert camera.focal_health().error == 0
    nav.leave_group(camera)
    with guide.step('Close the menu'):
        nav.close_page(camera)
