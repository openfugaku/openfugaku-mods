"""X-T4 2.12: IMAGE QUALITY SETTING > SURROUND VIEW in the Focal menu, every value through the keypad.

The X-T4 compiles the X-T3's Focal page and the same rows, and its camera answers the X-T3's navigation, so the
X-T3 guide's steps and checks run here unchanged."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.surround-view.walkthroughs.bodies.xt3_menu')


@walkthrough('Choose SURROUND VIEW on the X-T4', role='test')
def surround_view_row(camera, guide):
    shared.surround_view_row(camera, guide)
