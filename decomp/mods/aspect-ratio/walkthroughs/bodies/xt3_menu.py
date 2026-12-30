"""X-T3 5.11: IMAGE QUALITY SETTING > ASPECT RATIO in the Focal menu, every value through the keypad."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav
from tools.walkthroughs.framing.outcomes import ASPECTS, OPTIONAL_ASPECTS

# X-Processor 4's fixed list has 21:9 beside the shared presets, stored as 7:3, and names the format of 65:24
# (lib/aspect-choice).
CODES = {aspect.label: aspect.code for aspect in (*ASPECTS, *OPTIONAL_ASPECTS)} | {'21:9': 7 | 3 << 16, '1.43:1': 143 | 100 << 16}
CODES['65:24 TX-1 (XPAN)'] = CODES['65:24']


def choose_every_ratio(camera, guide, observe=None):
    """Choose each ratio of the row; `observe` reads the open list (focal_nav.walk_picker)."""
    nav.open_page(camera)
    choices = nav.walk_picker(camera, guide, 'ASPECT RATIO',
                              lambda: nav.mod_int(camera, 'shape_aspect_ratio'), CODES, observe=observe)
    assert choices[3] == '21:9' and list(choices[5:8]) == ['3:2', '1.43:1', '4:3'] and len(choices) == 11, choices
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('Choose ASPECT RATIO on the X-T3', role='test')
def aspect_ratio_row(camera, guide):
    choose_every_ratio(camera, guide)
