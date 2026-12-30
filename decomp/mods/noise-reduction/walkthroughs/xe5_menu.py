from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, stock_menu


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('HIGH ISO NR BELOW -4 on X-E5 1.12', role='test')
def xe5_noise_gain(camera, guide):
    menu = CaptureChoices(camera, guide)
    menu.open('MOD SETTINGS')
    menu.exercise(menu.first_row('noise-reduction'), 'HIGH ISO NR BELOW -4', ('OFF', '-5', '-6', '-7'))
    menu.saved('high_iso_nr_extension', {'value': 3})
