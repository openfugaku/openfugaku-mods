"""X-T3 5.11: IMAGE QUALITY SETTING > COLOR CHROME FX BLUE in the Focal menu, every value through the keypad."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav


@walkthrough('Choose COLOR CHROME FX BLUE on the X-T3', role='test')
def color_chrome_blue(camera, guide):
    nav.open_page(camera)
    choices = nav.walk_picker(camera, guide, 'COLOR CHROME FX BLUE', lambda: nav.mod_int(camera, 'color_chrome_blue'))
    assert choices == ['OFF', 'WEAK', 'STRONG'], choices
    nav.close_page(camera)
    assert camera.focal_health().error == 0
