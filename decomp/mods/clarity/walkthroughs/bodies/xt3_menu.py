"""X-T3 5.11: IMAGE QUALITY SETTING > CLARITY in the Focal menu, every value through the keypad."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

X70_CLARITY_MAX = 5  # lib/clarity: the saved value is MAX - the picker index (+5 first, -5 last)


@walkthrough('Choose CLARITY on the X-T3', role='test')
def clarity_row(camera, guide):
    nav.open_page(camera)
    value = lambda: nav.local_int(camera, 'clarity_value')
    choices = nav.walk_picker(camera, guide, 'CLARITY', value, lambda index: X70_CLARITY_MAX - index)
    assert len(choices) == 11, choices
    nav.close_page(camera)
    assert camera.focal_health().error == 0
