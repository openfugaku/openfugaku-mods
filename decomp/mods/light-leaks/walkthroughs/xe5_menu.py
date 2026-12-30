from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, stock_menu


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('LIGHT LEAKS on X-E5 1.12', role='test')
def xe5_light_leaks(camera, guide):
    menu = CaptureChoices(camera, guide)
    menu.open('MOD SETTINGS')
    menu.exercise(menu.first_row('light-leaks'), 'LIGHT LEAKS', (
        'OFF', 'SUBTLE WARM', 'SUBTLE RED', 'SUBTLE RAINBOW',
        'STRONG WARM', 'STRONG RED', 'STRONG RAINBOW'))
    menu.saved('light_leaks', {'value': 6})
    assert camera.take_photo()['path']
