"""X-T4 2.12: IMAGE QUALITY SETTING > HALATION, right after CLARITY, > STRENGTH, COLOR and SIZE in the Focal menu.
Every value of each row is
applied through the keypad and read back from the mod's own state (halation_strength, halation_color, halation_size:
the menu index). The shared halation guides need decoded stock menus, ui_input_settings and set_scene_rgb, which the
X-T4 does not provide; walk_picker applies the starting value last, so the camera ends as it began."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav

ROWS = (('STRENGTH', 'halation_strength', ['OFF', 'WEAK', 'MEDIUM', 'STRONG', 'ULTRA']),
        ('COLOR', 'halation_color', ['WARM', 'NEUTRAL', 'RED']),
        ('SIZE', 'halation_size', ['REALISTIC', 'MEDIUM', 'LARGE']))


@walkthrough('Choose HALATION on the X-T4', role='test')
def halation(camera, guide):
    nav.open_page(camera)          # IMAGE QUALITY SETTING is the first tab
    nav.enter_group(camera, 'HALATION')
    for label, symbol, expected in ROWS:
        choices = nav.walk_picker(camera, guide, label, lambda symbol=symbol: nav.mod_int(camera, symbol))
        assert choices == expected, (label, choices)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
