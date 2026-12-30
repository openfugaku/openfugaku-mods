from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, stock_menu


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('FILM BORDERS on X-E5 1.12', role='test')
def xe5_borders(camera, guide):
    menu = CaptureChoices(camera, guide)
    menu.open('MOD SETTINGS')
    menu.exercise(menu.first_row('film-borders'), 'FILM BORDERS', (
        'OFF', '35MM NEGATIVE', '35MM SLIDE', 'INSTANT', 'THIN BLACK', '35-TO-120'))
    menu.saved('film_borders', {'value': 5})
    assert camera.take_photo()['path']
