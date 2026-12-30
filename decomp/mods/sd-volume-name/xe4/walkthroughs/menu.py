"""X-E4 2.01: SET UP > SAVE DATA SET-UP > FORMAT CARD NAME in the Focal menu, every value through the keypad."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xe4_201 import focal_nav as nav

SET_UP = 'SET UP'


@walkthrough('Choose FORMAT CARD NAME on the X-E4', role='test')
def format_card_name_row(camera, guide):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, 'SAVE DATA SET-UP')
    choices = nav.walk_picker(camera, guide, 'FORMAT CARD NAME',
                              lambda: nav.mod_int(camera, 'save_data_date_card_name'),
                              {'OFF': 0, 'ON': 1})
    assert sorted(choices) == ['OFF', 'ON'], choices
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
