"""X-S10 3.11: I.Q. > MATTE in the Focal menu, every value through the keypad.

MATTE is an I.Q. row (matte/inset_menu.c), listed on the Focal page's first tab after HIGHLIGHT METERING. Each
choice is applied with MENU/OK and checked in the mod's own value (`FM_Matte_choice`, the menu index); walk_picker
applies the starting value last, so the camera ends as it began. xs10_photo.py checks MATTE in the photograph."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

LABELS = ['OFF', 'WHITE THIN', 'WHITE MEDIUM', 'WHITE THICK', 'BLACK THIN', 'BLACK MEDIUM', 'BLACK THICK']


@walkthrough('Choose MATTE on the X-S10', role='test')
def matte_row(camera, guide):
    nav.open_page(camera)
    if nav.state(camera).tab:
        nav.rail_to(camera, 0)              # I.Q. is the first tab
    choices = nav.walk_picker(camera, guide, 'MATTE', lambda: nav.mod_int(camera, 'FM_Matte_choice'))
    assert choices == LABELS, choices
    nav.close_page(camera)
    assert camera.focal_health().error == 0
