"""X-S10 3.11: IMAGE QUALITY SETTING > IMAGE QUALITY in the Focal menu, the X-T3 guide's walk: every stock quality and
the mod's ULTRAFINE and ULTRAFINE+RAW through the keypad, read back from the mod's state. Stock's keys here are 1, 2, 4,
5 and 6 (0 and 3 are the SUPER FINE pair no list of this body shows, 7 asks for the aggregate availability), so the
mod's keys are 8 and 9. The mode dial stands on M: at AUTO stock's row state (0x0211c938) hides RAW."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

shared = import_module('decomp.mods.jpeg-max.walkthroughs.bodies.xt3_menu')
CHOICES = ['ULTRAFINE', 'FINE', 'NORMAL', 'ULTRAFINE+RAW', 'FINE+RAW', 'NORMAL+RAW', 'RAW']


@walkthrough('Choose ULTRAFINE and ULTRAFINE+RAW as IMAGE QUALITY on the X-S10', role='test')
def jpeg_max_rows(camera, guide):
    if camera.control_position('mode_dial') != 'M':
        camera.set_mode_dial('M')
    choices = shared.choose_every_quality(camera, guide, {'ULTRAFINE': 8, 'ULTRAFINE+RAW': 9})
    assert choices == CHOICES, choices
