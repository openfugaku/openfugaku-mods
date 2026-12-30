"""X-S10 3.11: SMOOTH SKIN EFFECT smooths the still at WEAK and STRONG, chosen on the I.Q. menu.

The row sits right after the stock COLOR CHROME EFFECT row (XPP_SMOOTH_SKIN_AFTER_KEY 0x118), the X100VI's
order. The guide reaches it by the tables the firmware links (`emulator.viewer.xs10_311.stock_paths`). It chooses
WEAK, STRONG and then OFF, and takes a still after each commit. After a WEAK or STRONG still, lib/smooth-skin's
pass has run once more over the main picture's saved window (`smooth_skin_shots`). It has the level and the
6240-pixel width, and it completed (`smooth_skin_last_status` 0). The still chain reports it among the passes that
ran (`xpp_still_ran` bit 9). An OFF still runs no pass. Each still is a 6240x4160 JPEG. A second OFF still follows
the first. The STRONG still differs from the OFF still in more pixels than the two OFF stills differ from each
other. The board's scene (colour bars over a grey ramp) holds almost no fine texture, so the changes are small. The
WEAK still is the first after the setup, which is exposed apart from the later ones, so its difference is only
printed. The guide leaves the row at OFF.

A build that links Focalized UI opens its Focal page on MENU/OK in place of the stock menu. The page lists the same
I.Q. rows from the stock tables, so there the row is chosen on its Focal picker by the same choice index
(`emulator.viewer.xs10_311.focal_nav`), and the row must then show the choice's caption."""
from io import BytesIO

from PIL import Image, ImageChops, ImageFilter, ImageStat

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs

from emulator.viewer.xs10_311.stock_paths import open_table_holding
from emulator.viewer.xt4_212.stock_menu import StockMenu

L = (6240, 4160)
ITEM, VALUE = 'smooth_skin_item', 'smooth_skin_level'
OFF, WEAK, STRONG = 0, 1, 2                        # X70_SMOOTH_SKIN_*, the popup's rows
LABELS = ('OFF', 'WEAK', 'STRONG')
TITLE, IMAGE_QUALITY = 'SMOOTH SKIN EFFECT', 'IMAGE QUALITY SETTING'   # the Focal row and its rail tab
SMOOTH_RAN = 1 << 9                                # xpp_still_ran's smooth skin bit (x100f-212/chain.c published())
COUNTERS = ('smooth_skin_shots', 'smooth_skin_last_status', 'smooth_skin_last_level', 'smooth_skin_last_width',
            'xpp_still_ran')


def _counters(camera):
    return {name: camera.mod_value(name) for name in COUNTERS}


def _shoot(camera, guide, text):
    with guide.step(text):
        photo = camera.take_photo()
        data = camera.card_file(photo['path'])
        assert data, photo['path']
        image = Image.open(BytesIO(data))
        image.load()
        assert image.size == L, (photo['path'], image.size)
        return dict(path=photo['path'], image=image.convert('L'))


def _texture(image):
    """The mean absolute difference (0..255) of a luma picture from its 5x5 box blur: the fine texture it holds."""
    return ImageStat.Stat(ImageChops.difference(image, image.filter(ImageFilter.BoxBlur(2)))).mean[0]


def _difference(image, reference):
    """(mean absolute difference, pixels that differ, largest difference) of two luma pictures."""
    delta = ImageChops.difference(image, reference)
    histogram = delta.histogram()
    largest = max(value for value, count in enumerate(histogram) if count)
    return round(ImageStat.Stat(delta).mean[0], 3), sum(histogram[1:]), largest


def _choose_stock(camera, guide, level):
    """The row on the stock I.Q. menu; returns the call that closes the menu."""
    menu = StockMenu(camera)
    menu.open()
    with guide.step('Choose I.Q. > SMOOTH SKIN EFFECT'):
        page = open_table_holding(camera, menu, ITEM)
        menu.highlight(ITEM)
    menu.enter(ITEM)
    with guide.step(f'Choose {LABELS[level]}'):
        menu.highlight_choice(level)
    menu.apply(page)
    return menu.close


def _choose_focal(camera, guide, level):
    """The row on the Focal page's I.Q. tab; returns the call that closes the page."""
    from emulator.viewer.xs10_311 import focal_nav as nav
    nav.open_page(camera)
    tab = nav.tab_index(camera, IMAGE_QUALITY)
    if nav.state(camera).tab != tab:
        nav.rail_to(camera, tab)
    with guide.step('Choose I.Q. > SMOOTH SKIN EFFECT'):
        nav.open_picker(camera, TITLE)
    with guide.step(f'Choose {LABELS[level]}'):
        nav.apply_choice(camera, level)
    nav.wait_row_shows(camera, TITLE, LABELS[level])

    def close():
        nav.close_page(camera)
        assert camera.focal_health().error == 0
        record = camera.catalog.modes['record']
        camera.wait_until(lambda: not camera.menu_open() and camera.mode() == record and camera._drawn(),
                          'a drawn REC screen after the Focal page', seconds=5)
    return close


def _choose_and_shoot(camera, guide, level, shots):
    focal = getattr(camera, 'focalized_ui_menu', None) is not None
    close = (_choose_focal if focal else _choose_stock)(camera, guide, level)

    def verify(camera, guide):
        with guide.step(f'SMOOTH SKIN EFFECT is {LABELS[level]}'):
            assert camera.mod_value(VALUE) == level, (LABELS[level], camera.mod_value(VALUE))
        close()
        before = _counters(camera)
        shots[level] = _shoot(camera, guide, f'Take a still with SMOOTH SKIN EFFECT {LABELS[level]}')
        after = _counters(camera)
        with guide.step(f'The SMOOTH SKIN pass {"ran" if level else "did not run"} on the still'):
            if level:
                assert after['smooth_skin_shots'] == before['smooth_skin_shots'] + 1, (before, after)
                assert after['smooth_skin_last_level'] == level, after
                assert after['smooth_skin_last_width'] == L[0], after
                assert after['smooth_skin_last_status'] == 0, after
                assert after['xpp_still_ran'] & SMOOTH_RAN, after
            else:
                assert after['smooth_skin_shots'] == before['smooth_skin_shots'], (before, after)
                assert not after['xpp_still_ran'] & SMOOTH_RAN, after
        print(f'SMOOTH SKIN {LABELS[level]}: {after}')
    camera.verify_option(ITEM, level, verify)


@still_capture_inputs
@walkthrough('SMOOTH SKIN EFFECT smooths the still at WEAK and STRONG on the X-S10', role='test')
def smooth_skin_capture(camera, guide):
    camera.prepare_still_capture()
    assert camera.mod_value(VALUE) == OFF, 'SMOOTH SKIN EFFECT starts OFF'
    shots = {}
    for level in (WEAK, STRONG, OFF):
        _choose_and_shoot(camera, guide, level, shots)
    again = _shoot(camera, guide, 'Take another still with SMOOTH SKIN EFFECT OFF')
    with guide.step('The STRONG still differs from the OFF still, and two OFF stills do not'):
        texture = {LABELS[level]: round(_texture(shot['image']), 3) for level, shot in shots.items()}
        difference = {name: _difference(image, shots[OFF]['image']) for name, image in (
            ('WEAK', shots[WEAK]['image']), ('STRONG', shots[STRONG]['image']), ('OFF again', again['image']))}
        print(f'SMOOTH SKIN luma texture {texture}; from the OFF still (mean, pixels changed, largest change) '
              f'{difference}')
        # The first still after the setup is exposed apart from the later ones (the X-S10 still guides), so WEAK
        # is reported, not checked.
        assert difference['STRONG'][1] > difference['OFF again'][1], difference
