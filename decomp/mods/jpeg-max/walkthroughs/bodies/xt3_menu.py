"""X-T3 5.11: IMAGE QUALITY SETTING > IMAGE QUALITY in the Focal menu. The picker lists the five stock qualities
and the mod's ULTRAFINE (key 6, standing on FINE) and ULTRAFINE+RAW (key 7, standing on FINE+RAW); each is applied
through the keypad and read back from the mod's own state (jpeg_max_enabled and jpeg_max_value,
lib/encoder/xpp/ultrafine-choice). A stock quality leaves the mod disabled. The X-S10's guide runs the same walk
with its keys."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

STOCK_CHOICES = 5


class _Keys(dict):
    """The mod key a choice caption leaves selected: ULTRAFINE's or 0 for a stock quality."""

    def __missing__(self, caption):
        return 0


def _selected(camera):
    """0 while a stock quality is current, else the mod's extra key."""
    return nav.mod_int(camera, 'jpeg_max_value') if nav.mod_int(camera, 'jpeg_max_enabled') else 0


def choose_every_quality(camera, guide, extras):
    """Apply every choice of the picker; `extras` holds the mod's keys by caption."""
    assert nav.mod_int(camera, 'jpeg_max_status') == 0, nav.mod_int(camera, 'jpeg_max_status')
    nav.open_page(camera)
    choices = nav.walk_picker(camera, guide, 'IMAGE QUALITY', lambda: _selected(camera), _Keys(extras))
    assert len(choices) == STOCK_CHOICES + len(extras) and set(extras) <= set(choices), choices
    nav.close_page(camera)
    assert camera.focal_health().error == 0
    return choices


@walkthrough('Choose ULTRAFINE and ULTRAFINE+RAW as IMAGE QUALITY on the X-T3', role='test')
def jpeg_max_rows(camera, guide):
    choose_every_quality(camera, guide, {'ULTRAFINE': 6, 'ULTRAFINE+RAW': 7})
