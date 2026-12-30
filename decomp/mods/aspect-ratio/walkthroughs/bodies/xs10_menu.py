"""X-S10 3.11: I.Q. > ASPECT RATIO in the Focal menu, every value through the keypad.

The X-S10 compiles the X-T3's Focal page and the same row, so the X-T3 guide's steps and checks run
here unchanged through the shared published-state navigation; only the guide this body reports is its own."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.aspect-ratio.walkthroughs.bodies.xt3_menu')


@walkthrough('Choose ASPECT RATIO on the X-S10', role='test')
def aspect_ratio_row(camera, guide):
    shared.aspect_ratio_row(camera, guide)
