"""X-S10 3.11: I.Q. > SHAPE & ASPECT > DESQUEEZE JPEG, the X-T3 guide's walk: ON (the default) and OFF through the keypad."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built

shared = import_module('decomp.mods.desqueeze-jpeg.walkthroughs.bodies.xt3_menu')


@needs_built('focalized-ui')
@walkthrough('Choose DESQUEEZE JPEG on the X-S10', role='test')
def desqueeze_jpeg_row(camera, guide):
    shared.desqueeze_jpeg_row(camera, guide)
