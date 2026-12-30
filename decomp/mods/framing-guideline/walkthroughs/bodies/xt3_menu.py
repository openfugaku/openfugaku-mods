"""X-T3 5.11: FRAMING GUIDELINE in I.Q. > SHAPE & ASPECT and in SET UP > SCREEN SET-UP, every value through the keypad."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

SET_UP = 'SET UP'


@walkthrough('Choose FRAMING GUIDELINE on the X-T3', role='test')
def framing_guideline_row(camera, guide):
    nav.open_page(camera)
    nav.enter_group(camera, 'SHAPE & ASPECT')
    # Row 0 is STOCK GUIDE (shape_guide -1); row r is the mod's guide type r + 3.
    choices = nav.walk_picker(camera, guide, 'FRAMING GUIDELINE', lambda: nav.mod_int(camera, 'shape_guide'),
                              lambda index: -1 if index == 0 else index + 3)
    assert choices[0] == 'STOCK GUIDE' and choices[-1] == 'DYNAMIC SYMMETRY' and len(choices) == 7, choices
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('Choose SCREEN SET-UP > FRAMING GUIDELINE on the X-T3', role='test')
def screen_set_up_framing_guideline(camera, guide):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, 'SCREEN SET-UP')
    nav.walk_picker(camera, guide, 'FRAMING GUIDELINE')
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
