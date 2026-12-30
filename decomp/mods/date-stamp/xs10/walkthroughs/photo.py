"""X-S10 3.11: DATE STAMP in the photograph.

The camera starts with DATE STAMP saved ON: one photograph with it, and one after its row is OFF. `stamp_pixels` renders the stamp with the mod's own code over
the OFF photograph, from the camera's date in the JPEG's Exif: the ON photograph matches it in the stamp's box and is
the OFF photograph everywhere else."""
from importlib import import_module

from emulator.viewer.xs10_311 import focal_nav as nav
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.still_photos import Photographs, saved

stamp_pixels = import_module('decomp.mods.date-stamp.walkthroughs.stamp_pixels')
STAMP = ('FILM EFFECTS', 'DATE STAMP')


@still_capture_inputs
@card_files(saved({'date-stamp': {'on': 'on'}}))
@walkthrough('Stamp the date on a photograph on the X-S10', role='test')
def date_in_photograph(camera, guide):
    photographs = Photographs(camera, guide, nav)
    photographs.start('stamp')
    on = photographs.take('DATE STAMP on', 'stamp')
    assert nav.mod_int(camera, 'date_stamp_last_status') == 0
    photographs.choose((STAMP, 'STAMP', 'OFF'))
    off = photographs.take('DATE STAMP off')
    with guide.step('The photograph carries its date in the lower right corner'):
        stamp_pixels.check(guide, on, off)
