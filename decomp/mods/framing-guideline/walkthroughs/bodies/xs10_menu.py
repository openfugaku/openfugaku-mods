"""X-S10 3.11: I.Q. > SHAPE & ASPECT > FRAMING GUIDELINE in the Focal menu, every value through the keypad.

The X-S10 compiles the X-T3's Focal page and the same row, so the X-T3 guide's steps and checks
run here unchanged through the shared published-state navigation; only the guide this body reports is its own."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.framing-guideline.walkthroughs.bodies.xt3_menu')


@walkthrough('Choose FRAMING GUIDELINE on the X-S10', role='test')
def framing_guideline_row(camera, guide):
    shared.framing_guideline_row(camera, guide)
