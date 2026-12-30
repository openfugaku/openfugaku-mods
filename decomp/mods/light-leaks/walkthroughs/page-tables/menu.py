"""X-T3 5.11: I.Q. > FILM EFFECTS > LIGHT LEAKS > LEAKS, COLOR and EXPIRED in the Focal menu, every value through the
keypad.

Each choice is applied with MENU/OK and checked in the mod's own state (light_leaks_level, light_leaks_color,
light_leaks_expired: the menu index); walk_picker applies the starting value last, so the camera ends as it began."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav


@walkthrough('Choose LIGHT LEAKS on the X-T3', role='test')
def light_leaks(camera, guide):
    nav.open_page(camera)
    if nav.state(camera).tab:
        nav.rail_to(camera, 0)              # I.Q. is the first tab
    nav.enter_group(camera, 'FILM EFFECTS')
    with guide.step('Choose FILM EFFECTS > LIGHT LEAKS'):
        nav.goto_row(camera, 'LIGHT LEAKS')
    nav.enter_group(camera, 'LIGHT LEAKS')
    rows = (('LEAKS', 'light_leaks_level', ['OFF', 'SUBTLE', 'STRONG']),
            ('COLOR', 'light_leaks_color', ['WARM', 'RED', 'RAINBOW']),
            ('EXPIRED', 'light_leaks_expired', ['OFF', 'ON']))
    for label, symbol, expected in rows:
        choices = nav.walk_picker(camera, guide, label, lambda symbol=symbol: nav.mod_int(camera, symbol))
        assert choices == expected, (label, choices)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
