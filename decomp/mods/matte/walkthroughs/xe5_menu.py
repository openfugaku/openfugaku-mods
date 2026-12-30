from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, check_saved_size, stock_menu

THICK = 100     # per mille of the picture width: matte/arch/aarch64/crop.c
STEP = 64       # the XP5 window's horizontal alignment: lib/picture-shape/xp5/window.c


def _matte_window(width, height, border_per_mille):
    """The saved window of a matte, as FM_crop_compose (lib/capture-crop/composition.c) trims the
    sides of the picture so the border fits; the height stays the picture's."""
    border = (width * border_per_mille // 1000) & ~1
    span = width - height
    steps = max(1, (border * span * 2 + height * STEP) // (2 * height * STEP))
    return width - 2 * steps * STEP, height


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('MATTE on X-E5 1.12', role='test')
def xe5_matte(camera, guide):
    menu = CaptureChoices(camera, guide)
    menu.open('SHAPE & ASPECT')
    menu.exercise(menu.shape_row('matte'), 'MATTE', (
        'OFF', 'WHITE THIN', 'WHITE MEDIUM', 'WHITE THICK',
        'BLACK THIN', 'BLACK MEDIUM', 'BLACK THICK'))
    menu.saved('matte', {'value': 6})
    photo = camera.take_photo()
    width, height = menu.target['still_sizes'][:2]
    check_saved_size(camera.card_file(photo['path']), _matte_window(width, height, THICK))
