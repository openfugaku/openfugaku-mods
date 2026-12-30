from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, check_saved_size, stock_menu


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('DESQUEEZE JPEG on X-E5 1.12', role='test')
def xe5_desqueeze_jpeg(camera, guide):
    menu = CaptureChoices(camera, guide)
    menu.open('SHAPE & ASPECT')
    menu.exercise(menu.shape_row('desqueeze-jpeg'), 'DESQUEEZE JPEG', (
        'OFF', '1.25X', '1.33X', '1.50X',
        '1.60X', '1.80X', '2.00X'))
    menu.saved('desqueeze_jpeg', {'value': 6})
    photo = camera.take_photo()
    # 2.00X keeps the width of the stock L 3:2 picture and half its rows.
    width, height = menu.target['still_sizes'][:2]
    check_saved_size(camera.card_file(photo['path']), (width, height // 2))
