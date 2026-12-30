"""X-T3 5.11: I.Q. > FILM EFFECTS > DATE STAMP > STAMP, STYLE, FORMAT and CORNER in the Focal menu, every value through
the keypad.

Each choice is applied with MENU/OK and checked in the mod's own state (date_stamp_on, date_stamp_style,
date_stamp_format, date_stamp_corner: the menu index); walk_picker applies the starting value last, so the camera ends
as it began."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav


@walkthrough('Choose DATE STAMP on the X-T3', role='test')
def date_stamp(camera, guide):
    nav.open_page(camera)
    if nav.state(camera).tab:
        nav.rail_to(camera, 0)              # I.Q. is the first tab
    nav.enter_group(camera, 'FILM EFFECTS')
    with guide.step('Choose FILM EFFECTS > DATE STAMP'):
        nav.goto_row(camera, 'DATE STAMP')
    nav.enter_group(camera, 'DATE STAMP')
    rows = (('STAMP', 'date_stamp_on', ['OFF', 'ON']),
            ('STYLE', 'date_stamp_style', ['ORANGE LED', 'WHITE', 'YELLOW']),
            ('FORMAT', 'date_stamp_format', ["'YY MM DD", "DD MM 'YY", "MM DD 'YY", 'TIME']),
            ('CORNER', 'date_stamp_corner', ['BOTTOM RIGHT', 'BOTTOM LEFT']))
    for label, symbol, expected in rows:
        choices = nav.walk_picker(camera, guide, label, lambda symbol=symbol: nav.mod_int(camera, symbol))
        assert choices == expected, (label, choices)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
