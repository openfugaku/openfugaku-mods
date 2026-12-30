from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.xe5_choices import CaptureChoices, check_saved_size, stock_menu

STEP, ROW = 64, 8   # the XP5 window's alignment: lib/picture-shape/xp5/window.c


def _cropped(width, height, percent):
    """The saved window of a digital crop as FM_crop_compose (lib/capture-crop/composition.c)
    centers it: the sides trimmed in whole steps, the height kept in proportion, in whole rows."""
    want = width * 100 // percent
    left = ((width - want) // 2 + STEP // 2) // STEP * STEP
    kept = width - 2 * left
    unit = width * ROW
    return kept, (kept * height + unit // 2) // unit * ROW


@needs_built('lib-menu-projection/xp5')
@stock_menu
@walkthrough('DIGITAL CROP on X-E5 1.12', role='test')
def xe5_digital_crop(camera, guide):
    menu = CaptureChoices(camera, guide)
    menu.open('SHAPE & ASPECT')
    menu.exercise(menu.shape_row('digital-crop'), 'DIGITAL CROP', (
        '1.00x', '1.25x', '1.40x', '1.60x', '2.00x'))
    menu.saved('digital_crop', {'value': 4})
    # Stock L 3:2 input with the other shape controls at their defaults.
    photo = camera.take_photo()
    width, height = menu.target['still_sizes'][:2]
    exif = check_saved_size(camera.card_file(photo['path']), _cropped(width, height, 200))
    # The stock XP5 fixtures use an 18 mm lens with a 27 mm equivalent.
    assert exif[0x920A] == 18 and exif[0xA405] == 54
