"""X-T3 5.11: I.Q. > SHAPE & ASPECT > SURROUND VIEW in the Focal menu, every value through the keypad."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav


def choose_every_view(camera, guide):
    nav.open_page(camera)
    nav.enter_group(camera, 'SHAPE & ASPECT')
    choices = nav.walk_picker(camera, guide, 'SURROUND VIEW', lambda: nav.mod_int(camera, 'shape_surround_view'))
    assert choices == ['BLACK', 'SEMI-TRANSPARENT', 'LINE'], choices
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('Choose SURROUND VIEW on the X-T3', role='test')
def surround_view_row(camera, guide):
    choose_every_view(camera, guide)
