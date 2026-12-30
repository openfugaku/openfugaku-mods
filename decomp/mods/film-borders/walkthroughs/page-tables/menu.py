"""X-T3 5.11: I.Q. > FILM EFFECTS > FILM BORDERS > BORDERS and STYLE, and FILM EFFECTS > NEGATIVE, in the Focal menu,
every value through the keypad.

Each choice is applied with MENU/OK and checked in the mod's own state (borders_enabled, borders_style,
negative_enabled: the menu index); walk_picker applies the starting value last, so the camera ends as it began."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

STYLES = ['35MM NEGATIVE', '35MM SLIDE', 'INSTANT', 'THIN BLACK', '35-TO-120']


@walkthrough('Choose FILM BORDERS and NEGATIVE on the X-T3', role='test')
def film_borders(camera, guide):
    nav.open_page(camera)
    if nav.state(camera).tab:
        nav.rail_to(camera, 0)              # I.Q. is the first tab
    nav.enter_group(camera, 'FILM EFFECTS')
    with guide.step('Choose FILM EFFECTS > FILM BORDERS'):
        nav.goto_row(camera, 'FILM BORDERS')
    nav.enter_group(camera, 'FILM BORDERS')
    borders = nav.walk_picker(camera, guide, 'BORDERS', lambda: nav.mod_int(camera, 'borders_enabled'))
    assert borders == ['OFF', 'ON'], borders
    styles = nav.walk_picker(camera, guide, 'STYLE', lambda: nav.mod_int(camera, 'borders_style'))
    assert styles == STYLES, styles
    nav.leave_group(camera)
    negative = nav.walk_picker(camera, guide, 'NEGATIVE', lambda: nav.mod_int(camera, 'negative_enabled'))
    assert negative == ['OFF', 'ON'], negative
    nav.close_page(camera)
    assert camera.focal_health().error == 0
