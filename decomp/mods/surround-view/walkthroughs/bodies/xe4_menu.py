"""X-E4 2.01: SURROUND VIEW in the Focal menu, every value through the keypad.

The X-E4 compiles the X-T3's Focal page and the same row, so the X-T3 guide's steps and checks run
here unchanged through the shared published-state navigation; only the guide this body reports is its own."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.surround-view.walkthroughs.bodies.xt3_menu')


@walkthrough('Choose SURROUND VIEW on the X-E4', role='test')
def surround_view_row(camera, guide):
    shared.surround_view_row(camera, guide)
