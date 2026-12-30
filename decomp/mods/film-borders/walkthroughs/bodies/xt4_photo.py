"""X-T4 2.12: photos with EXPIRED FILM, FILM BORDERS, DATE STAMP and VIGNETTE, each compared with a plain photo.

The four mods run in lib/still-passes' chain. The guide shoots the declared scene once with every effect OFF and once
with each effect alone, decodes each saved JPEG, and checks that the picture changed where the effect draws: the frame's
edges for THIN BLACK borders, the lower right corner for the stamp, the corners more than the middle for VIGNETTE, and
anywhere for EXPIRED. A second plain photo at the end must match the first, so no effect outlives its setting."""
from io import BytesIO

from PIL import Image, ImageChops, ImageStat

from emulator.viewer.xt4_212 import focal_nav as nav
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import still_capture_inputs

REC_SETTLE = 1_000_000_000          # instructions: a press in the first moment of REC is dropped
SIZE = (624, 416)                   # each photo is compared at a tenth of 6240x4160
EFFECTS, LEAKS = ('FILM EFFECTS',), ('FILM EFFECTS', 'LIGHT LEAKS')
BORDERS, STAMP = ('FILM EFFECTS', 'FILM BORDERS'), ('FILM EFFECTS', 'DATE STAMP')
# effect -> [(page path, row, choice while shooting, choice after)]
CASES = {
    'EXPIRED': [(LEAKS, 'EXPIRED', 'ON', 'OFF')],
    'FILM BORDERS': [(BORDERS, 'STYLE', 'THIN BLACK', '35MM NEGATIVE'), (BORDERS, 'BORDERS', 'ON', 'OFF')],
    'DATE STAMP': [(STAMP, 'STAMP', 'ON', 'OFF')],
    'VIGNETTE': [((), 'VIGNETTE', 'STRONG', 'OFF')],
}
SAME, CHANGED = 0.5, 1.0            # mean absolute difference, of 255


def _set(camera, guide, rows, column):
    nav.open_page(camera)
    if nav.state(camera).tab:
        nav.rail_to(camera, 0)
    for path, row, *choices in rows:
        with guide.step(f'Choose {" > ".join((*path, row))} > {choices[column]}'):
            for page in path:
                nav.enter_group(camera, page)
            nav.set_row(camera, row, choices[column])
            for _ in path:
                nav.leave_group(camera)
    nav.close_page(camera)


def _shoot(camera, guide, text):
    with guide.step(text):
        photo = camera.take_photo()
        camera._run_for(REC_SETTLE)     # a menu opened right after the save can be dismissed by the return to REC
        with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
            assert image.size == (6240, 4160), image.size
            return image.convert('RGB').resize(SIZE, Image.Resampling.BOX)


def _change(left, right):
    """Mean absolute difference over the whole picture, its middle, its edge, corners and the lower right area."""
    difference = ImageChops.difference(left, right).convert('L')
    width, height = SIZE

    def mean(*box):
        return ImageStat.Stat(difference.crop(box)).mean[0]
    corners = [mean(x, y, x + 60, y + 40) for x in (0, width - 60) for y in (0, height - 40)]
    return dict(whole=mean(0, 0, width, height), middle=mean(width // 3, height // 3, 2 * width // 3, 2 * height // 3),
                edge=mean(0, 0, width, 4), corners=sum(corners) / 4,
                stamp=mean(width * 6 // 10, height * 8 // 10, width, height), top_left=mean(0, 0, width // 2, height // 2))


@still_capture_inputs
@walkthrough('Take photos with EXPIRED FILM, FILM BORDERS, DATE STAMP and VIGNETTE on the X-T4', role='test')
@needs_built('light-leaks', 'date-stamp', 'tone-effects')
def still_effects(camera, guide):
    camera.prepare_still_capture()
    camera._run_for(REC_SETTLE)
    plain = _shoot(camera, guide, 'Take a photo with every effect OFF')
    changes = {}
    for effect, rows in CASES.items():
        _set(camera, guide, rows, 0)
        changes[effect] = _change(plain, _shoot(camera, guide, f'Take a photo with {effect}'))
        _set(camera, guide, rows, 1)
    changes['none'] = _change(plain, _shoot(camera, guide, 'Take a photo with every effect OFF again'))
    guide.report['picture_changes'] = changes
    assert changes['none']['whole'] < SAME, changes
    assert changes['EXPIRED']['whole'] > CHANGED, changes
    assert changes['FILM BORDERS']['edge'] > CHANGED, changes
    assert changes['DATE STAMP']['stamp'] > changes['DATE STAMP']['top_left'] + 0.1, changes
    assert changes['VIGNETTE']['corners'] > changes['VIGNETTE']['middle'] + CHANGED, changes
    assert camera.focal_health().error == 0
