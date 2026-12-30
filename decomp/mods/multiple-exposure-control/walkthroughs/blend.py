"""MULTIPLE EXPOSURE CONTROL through native input: the SHOOTING MENU row
appears only in MULTIPLE EXPOSURE drive, each choice is applied and a
double exposure shot with it, and HIDE FEATURES leaves the stock blend.
The second frame sees the stripes swapped, so BRIGHT and DARK each give a
flat field. RETRY retakes the last frame, and each review shows its frame
out of nine."""
import io

import numpy as np
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.developed_effects import SCENE_HEIGHT, SCENE_WIDTH, settle_exposure
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.menu_labels import HIDDEN, row_status as menu_row_status
from tools.walkthroughs import saved_settings

ADV = 15                 # DRIVE row value of ADV.
MULTIPLE_EXPOSURE = 1    # ADV. (setting 0x272) value; its drive icon shows two frames
ITEM = ref(menu='multiple_exposure_control_item')
FEATURE_KEY = 350
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
STRIPE = 816            # scene columns per stripe: six stripes, dark and light
SCENE_GRAYS = (20, 80)  # sRGB of the dark and light stripes
CHOICES = (('ADDITIVE', 'additive'), ('AVERAGE', None), ('BRIGHT', 'bright'), ('DARK', 'dark'))


def select_multiple_exposure(camera, guide):
    from emulator.viewer.stock_menu import descriptor
    with guide.step('Select ADV. > MULTIPLE EXPOSURE in DRIVE'):
        camera.press('drive', navigation=True)
        menu = camera.menu()
        drive = menu['parent_pointer'] or menu['pointer']
        rows = descriptor(camera.board.read_memory, drive, camera.catalog.menu_layout,
                          root_count=camera.catalog.data['menus']['root_count'])['raw_items']
        target, = (row['child_pointer'] for row in rows if row['value'] == ADV)
        if menu['parent_pointer']:
            camera.press('left', navigation=True)
        camera.until('down', lambda menu: menu['pointer'] == target, 16)
        camera.press('right', navigation=True)
        camera.until('up', lambda menu: menu['cursor'] == MULTIPLE_EXPOSURE, 4)
        camera.press('menu')
        camera.return_to_shooting()


def row_status(camera):
    status = menu_row_status(camera, ITEM)
    camera.return_to_shooting()
    return status


def saved(camera, expected):

    def ready():
        document = saved_settings.saved(camera)
        if not isinstance(document, dict):
            return False
        return document.get('multiple_exposure_control', {}).get('blend') == expected
    camera.wait_until(ready, f'{SETTINGS} multiple_exposure_control.blend = {expected}', seconds=15)


def set_stripes(camera, swapped):
    row = b''.join(bytes([SCENE_GRAYS[(x // STRIPE + swapped) % 2]]) * 3 for x in range(SCENE_WIDTH))
    camera.set_scene_rgb(SCENE_WIDTH, SCENE_HEIGHT, row * SCENE_HEIGHT)


def striped_scene(camera, guide):
    with guide.fixture(f'Vertical stripes {STRIPE} px wide at sRGB {SCENE_GRAYS[0]} and {SCENE_GRAYS[1]}'):
        set_stripes(camera, 0)
    settle_exposure(camera)


def stripes(ycc, phase):
    """Mean Y, Cb, Cr over the middle of the three stripes that are dark
    (phase 0) or light (phase 1) in the first frame."""
    width = ycc.shape[1]
    columns = [x for x in range(width) if (x * 6 // width) % 2 == phase
               and abs((x * 6 / width) % 1 - .5) < .25]
    return [float(ycc[:, columns, channel].mean()) for channel in range(3)]


KEY_NAMES = {'menu': 'MENU/OK', 'back': 'DISP/BACK', 'left': 'RETRY (LEFT)'}


def counter(camera):
    """The review page's frame counter as last drawn, e.g. '2/9'."""
    raw = camera.board.read_memory(camera.symbols['FM_multipleExposureControl_counter'], 8, 0)
    return raw.decode('utf-16-le').split('\0')[0]


def double_exposure(camera, guide, title, count=2, end='back', retry=(), counted=True):
    """COUNT frames with the stripes swapped on every other frame. Each but
    the last is accepted with MENU/OK; the last ends the sequence with END,
    DISP/BACK as on the newer bodies or MENU/OK (the ninth frame, or stock
    with the feature hidden), and one JPEG is saved. Each frame number in
    RETRY is first shot with the stripes the other way and retaken with
    RETRY (LEFT). While COUNTED, each review before the ninth shows the
    frame's number out of nine. Returns the JPEG's mean Y, Cb and Cr over
    the first frame's dark and light stripes."""
    from tools.walkthroughs.photos import saved_photos
    camera.return_to_shooting()
    settle_exposure(camera)
    before = set(saved_photos(camera.board, strict=True, store=camera.photo_store))
    pages = guide.report.setdefault('double_exposure_pages', [])

    def page():
        return camera.render_probe()['current_page']
    review_page = []  # frame 1's review; from frame 2 on stock shows another page while it merges

    def frame(text, key, number):
        """Frame NUMBER, its review page, then KEY back to the next state."""
        with guide.step(text):
            shooting = page()
            camera.expose_frame()
            camera.wait_until(lambda: page() != shooting and page() in (review_page or [page()]) and
                              camera.render_probe()['ui_idle'], 'stock review of the frame', seconds=30)
            review = page()
            review_page[:] = [review]
            if counted and number < 9:
                assert counter(camera) == f'{number}/9', counter(camera)
            camera.press(key, capture=False)
            camera.wait_until(lambda: page() != review, f'{KEY_NAMES[key]} leaves the review', seconds=30)
            pages.append(dict(title=title, frame=len(pages) + 1, shooting=shooting, review=review,
                              after=page()))
    for index in range(count):
        if index + 1 in retry:
            set_stripes(camera, (index + 1) % 2)
            frame(f'{title}: frame {index + 1} of {count} with the stripes the other way, RETRY', 'left',
                  index + 1)
        set_stripes(camera, index % 2)
        last = index == count - 1
        key = end if last else 'menu'
        frame(f'{title}: frame {index + 1} of {count}' + (', stripes swapped' if index % 2 else '') +
              (f', end with {KEY_NAMES[key]}' if last else ', MENU/OK'), key, index + 1)
    set_stripes(camera, 0)
    added = {}

    def jpeg():
        nonlocal added
        try:
            photos = saved_photos(camera.board, strict=True, store=camera.photo_store)
        except Exception:
            return False
        added = {path: row for path, row in photos.items() if path not in before}
        return len(added) == 1
    camera.wait_until(jpeg, 'one double-exposure JPEG on the SD card', seconds=30)
    (path, row), = added.items()
    with Image.open(io.BytesIO(camera.card_file(row['path']))) as image:
        ycc = np.asarray(image.convert('YCbCr').resize((256, 170)), dtype=np.float64)
    means = stripes(ycc, 0), stripes(ycc, 1)
    guide.report.setdefault('double_exposures', []).append(dict(title=title, path=row['path'], ycbcr=means))
    camera.return_to_shooting()
    return means


@still_capture_inputs
@walkthrough('Open MULTIPLE EXPOSURE CONTROL in MULTIPLE EXPOSURE drive')
def row(camera, guide):
    camera.prepare_still_capture()
    with guide.step('The SHOOTING MENU has no MULTIPLE EXPOSURE CONTROL in STILL IMAGE drive'):
        assert row_status(camera) == HIDDEN
    select_multiple_exposure(camera, guide)
    item = ref(menu='multiple_exposure_control_item')
    with guide.step(t'Choose {item.path()}'):
        assert row_status(camera) != HIDDEN
        camera.shooting_menu()
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(t'{item}'):
        assert camera.menu()['setting_id'] == camera.setting_id(
            camera.inventory.items[camera.symbols['multiple_exposure_control_item']]), camera.menu()
    camera.return_to_shooting()


@still_capture_inputs
@walkthrough('Shoot a double exposure with each MULTIPLE EXPOSURE CONTROL', start_from=row,
             role='hero', feature='multiple_exposure_control',
             hero=ref(menu='multiple_exposure_control_item'))
def blends(camera, guide):
    striped_scene(camera, guide)
    means = {}
    for index, (label, stored) in enumerate(CHOICES):
        apply_menu_choice(camera, guide, 'multiple_exposure_control_item', index, label)

        def verify(camera, guide):
            assert camera.word(camera.symbols['FM_multipleExposureControl_blend']) == index
            if stored:
                saved(camera, stored)
            means[label] = double_exposure(camera, guide, label)

        camera.verify_option('multiple_exposure_control_item', index, verify)
    (additive, _), (average, _) = means['ADDITIVE'], means['AVERAGE']
    with guide.step('ADDITIVE adds the frames; AVERAGE keeps one frame\'s brightness'):
        assert abs(additive[0] - 2 * average[0]) < 0.08 * additive[0], means
        for channel in (1, 2):
            assert abs(additive[channel] - 128) < 4 and abs(average[channel] - 128) < 4, means
    with guide.step('BRIGHT keeps the light stripes of both frames, DARK the dark ones'):
        for label in ('BRIGHT', 'DARK'):
            first, second = means[label]
            assert abs(first[0] - second[0]) < 3, means
            for channel in (1, 2):
                assert abs(first[channel] - 128) < 4, means
        assert means['BRIGHT'][0][0] > average[0] + 10 > means['DARK'][0][0] + 20, means


@still_capture_inputs
@walkthrough('HIDE FEATURES leaves the stock blend', start_from=blends)
def hidden(camera, guide):
    apply_menu_choice(camera, guide, 'multiple_exposure_control_item', 0, 'ADDITIVE')
    apply_menu_choice(camera, guide, f'fm_feature_row_{FEATURE_KEY}', 1, 'HIDE')
    camera.return_to_shooting()
    with guide.step('MULTIPLE EXPOSURE CONTROL is not in the SHOOTING MENU'):
        assert row_status(camera) == HIDDEN
    stock, _ = double_exposure(camera, guide, 'Hidden, ADDITIVE stored', end='menu', counted=False)
    apply_menu_choice(camera, guide, f'fm_feature_row_{FEATURE_KEY}', 0, 'SHOW')
    apply_menu_choice(camera, guide, 'multiple_exposure_control_item', 1, 'AVERAGE')
    average, _ = double_exposure(camera, guide, 'AVERAGE')
    with guide.step('The hidden double exposure is the stock AVERAGE'):
        assert abs(stock[0] - average[0]) < 2, (stock, average)
        for channel in (1, 2):
            assert abs(stock[channel] - 128) < 4, stock


def shoot_counts(camera, guide, counts):
    striped_scene(camera, guide)
    apply_menu_choice(camera, guide, 'multiple_exposure_control_item', 1, 'AVERAGE')
    return {count: double_exposure(camera, guide, f'AVERAGE, {count} frames', count=count,
                                   end='back' if count < 9 else 'menu')
            for count in counts}


def odd_counts(camera, guide, reference, count):
    """An odd count's stripes give one frame's dark and light values; AVERAGE
    weighs each frame 1/count, so they predict any other odd count."""
    means = shoot_counts(camera, guide, (reference, count))
    with guide.step(f'AVERAGE weighs each of {count} frames alike'):
        (first, second), (other_first, other_second) = means[reference], means[count]
        single = reference * (first[0] - second[0])     # one frame: dark minus light
        assert single < -60, means
        assert abs(count * (other_first[0] - other_second[0]) - single) < 3 * count, means
        assert abs(other_first[0] + other_second[0] - first[0] - second[0]) < 4, means


def even_counts(camera, guide, counts):
    """With frames weighed alike, an even count has as many dark as light
    frames over every stripe; blending pairwise would not."""
    means = shoot_counts(camera, guide, counts)
    with guide.step(f'AVERAGE of {counts[0]} and of {counts[1]} frames: every stripe alike'):
        for first, second in means.values():
            assert abs(first[0] - second[0]) < 3, means
        (a, b), (c, d) = means.values()
        assert abs(a[0] + b[0] - c[0] - d[0]) < 4, means


@still_capture_inputs
@walkthrough('MULTIPLE EXPOSURE of 3 and 9 frames', start_from=row)
def frames_3_9(camera, guide):
    odd_counts(camera, guide, 3, 9)


@still_capture_inputs
@walkthrough('MULTIPLE EXPOSURE of 5 and 7 frames', start_from=row)
def frames_5_7(camera, guide):
    odd_counts(camera, guide, 5, 7)


@still_capture_inputs
@walkthrough('MULTIPLE EXPOSURE of 2 and 8 frames', start_from=row)
def frames_2_8(camera, guide):
    even_counts(camera, guide, (2, 8))


@still_capture_inputs
@walkthrough('MULTIPLE EXPOSURE of 4 and 6 frames', start_from=row)
def frames_4_6(camera, guide):
    even_counts(camera, guide, (4, 6))


@still_capture_inputs
@walkthrough('RETRY retakes the last frame of a MULTIPLE EXPOSURE', start_from=row)
def retry(camera, guide):
    """Frames 2 and 3 are each shot first with the stripes the wrong way and
    retaken with RETRY against the blend so far. The JPEG equals three
    frames shot without a RETRY. Frame 1's RETRY is stock's (NOTES.md)."""
    means = shoot_counts(camera, guide, (3,))
    retaken = double_exposure(camera, guide, 'AVERAGE, 3 frames, 2 and 3 retaken', count=3, retry=(2, 3))
    with guide.step('The JPEG blends only the retaken frames'):
        (first, second), (other_first, other_second) = means[3], retaken
        assert first[0] - second[0] < -20, means
        for plain, retake in ((first, other_first), (second, other_second)):
            assert abs(plain[0] - retake[0]) < 2, (means, retaken)
