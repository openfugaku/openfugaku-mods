from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, stock_menu


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('ULTRAFINE JPEG on X-E5 1.12', role='test')
def xe5_ultrafine(camera, guide):
    menu = CaptureChoices(camera, guide)
    menu.open('MOD SETTINGS')
    menu.exercise(menu.first_row('jpeg-max'), 'ULTRAFINE JPEG', ('OFF', 'ON'))
    menu.saved('ultrafine_jpeg', {'value': 1})
