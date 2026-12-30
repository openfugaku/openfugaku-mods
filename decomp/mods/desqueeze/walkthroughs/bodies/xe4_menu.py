"""X-E4 2.01: I.Q. > SHAPE & ASPECT > DESQUEEZE, every value through the keypad, and the REC live view's video
layer letterboxed by the selected factor.

The X-E4 compiles the X-T3's Focal page and the same row and live view, whose fitted table and
register shadow words the X-T3 guide reads, so its steps and checks run here unchanged."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built

shared = import_module('decomp.mods.desqueeze.walkthroughs.bodies.xt3_menu')


@needs_built('focalized-ui')
@walkthrough('Choose DESQUEEZE on the X-E4', role='test')
def desqueeze_row(camera, guide):
    shared.desqueeze_row(camera, guide)


@needs_built('focalized-ui')
@walkthrough('DESQUEEZE letterboxes the REC live view on the X-E4', role='test')
def desqueeze_live_view(camera, guide):
    shared.desqueeze_live_view(camera, guide)
