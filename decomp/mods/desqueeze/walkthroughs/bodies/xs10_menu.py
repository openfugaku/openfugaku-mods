"""X-S10 3.11: I.Q. > SHAPE & ASPECT > DESQUEEZE in the Focal menu, every value through the keypad, and the REC live view's video
layer letterboxed by the selected factor.

The X-S10 compiles the X-T3's Focal page, and lib/menu/xpp places the page SHAPE & ASPECT with the DESQUEEZE row in the I.Q. list it draws from the
stock tables, so the X-T3 guide's steps and checks run here unchanged through the shared published-state navigation:
each choice is applied with MENU/OK and read back from the screen setting shape_desqueeze (0 OFF, else
the factor in hundredths), the starting value last; the live view guide picks 1.33X, returns to REC and checks the
display shadows lib/screen/xp4/live-stretch fitted (the X-S10's sites from its target defines) against stock's layer after OFF. The
stock-menu guides (xs10_stock_menu.py) are for a card without Focalized UI."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built

shared = import_module('decomp.mods.desqueeze.walkthroughs.bodies.xt3_menu')


@needs_built('focalized-ui')
@walkthrough('Choose DESQUEEZE on the X-S10', role='test')
def desqueeze_row(camera, guide):
    shared.desqueeze_row(camera, guide)


@needs_built('focalized-ui')
@walkthrough('DESQUEEZE letterboxes the REC live view on the X-S10', role='test')
def desqueeze_live_view(camera, guide):
    shared.desqueeze_live_view(camera, guide)
