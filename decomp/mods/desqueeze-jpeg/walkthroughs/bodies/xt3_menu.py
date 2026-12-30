"""X-T3 5.11: I.Q. > SHAPE & ASPECT > DESQUEEZE JPEG, both values through the keypad."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built

from emulator.viewer.xt3_511 import focal_nav as nav

# Row r of the picker is shape_desqueeze_jpeg's value: ON is 1, OFF is 0.
VALUES = [1, 0]


@needs_built('focalized-ui')
@walkthrough('Choose DESQUEEZE JPEG on the X-T3', role='test')
def desqueeze_jpeg_row(camera, guide):
    nav.open_page(camera)
    nav.enter_group(camera, 'SHAPE & ASPECT')
    choices = nav.walk_picker(camera, guide, 'DESQUEEZE JPEG', lambda: nav.mod_int(camera, 'shape_desqueeze_jpeg'),
                              lambda index: VALUES[index])
    assert choices == ['ON', 'OFF'], choices
    nav.close_page(camera)
    assert camera.focal_health().error == 0
