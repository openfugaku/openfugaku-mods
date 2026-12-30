"""X-T4 2.12: I.Q. > SHAPE & ASPECT > DESQUEEZE in the Focal menu, every value through the keypad, and the REC live view's video
layer letterboxed by the selected factor.

The X-T4 compiles the X-T3's Focal page, and lib/menu/xpp places the page SHAPE & ASPECT with the DESQUEEZE row in the I.Q. list it draws from the
stock tables, so the X-T3 guide's steps and checks run here unchanged, as on the X-S10. The live view guide reads the
display shadows live_view.c fitted at the X-T4's sites, from its target defines."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built

shared = import_module('decomp.mods.desqueeze.walkthroughs.bodies.xt3_menu')


@needs_built('focalized-ui')
@walkthrough('Choose DESQUEEZE on the X-T4', role='test')
def desqueeze_row(camera, guide):
    shared.desqueeze_row(camera, guide)


@needs_built('focalized-ui')
@walkthrough('DESQUEEZE letterboxes the REC live view on the X-T4', role='test')
def desqueeze_live_view(camera, guide):
    shared.desqueeze_live_view(camera, guide)
