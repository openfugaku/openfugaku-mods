from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, stock_menu


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('DATE STAMP on X-E5 1.12', role='test')
def xe5_date_stamp(camera, guide):
    menu = CaptureChoices(camera, guide)
    menu.open('MOD SETTINGS')
    menu.exercise(menu.first_row('date-stamp'), 'DATE STAMP', (
        'OFF', 'ORANGE DATE', 'WHITE DATE', 'YELLOW DATE',
        'ORANGE TIME', 'WHITE TIME', 'YELLOW TIME'))
    menu.saved('date_stamp', {'value': 6})
    assert camera.take_photo()['path']
