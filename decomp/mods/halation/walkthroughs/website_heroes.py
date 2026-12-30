"""Synthetic lamp scene photographs for HALATION's STRENGTH, COLOR and SIZE cards."""
from hashlib import sha256

import numpy as np

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.developed_effects import settle_exposure
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.photos import keep_photo
from . import shooting_menu as menu

STRENGTHS = menu.STRENGTHS
COLORS = menu.COLORS
SIZES = menu.SIZES
WIDTH, HEIGHT = menu.WIDTH, menu.HEIGHT
# One column a fifth of the way across, where the website frames these photos:
# three lamps of growing size above a lit window with a cross mullion, on a
# dark field. A mid-gray field on the right keeps exposure near normal.
COLUMN = WIDTH // 5
LAMPS = ((COLUMN, 420, 12), (COLUMN, 820, 25), (COLUMN, 1300, 60))
WINDOW = (COLUMN-380, 1850, COLUMN+380, 2650)
MULLION = 6
GRAY_X = 3000


def _website_scene_rgb():
    rgb = np.full((HEIGHT, WIDTH, 3), 8, np.uint8)
    rgb[:, GRAY_X:] = 110
    yy, xx = np.ogrid[:HEIGHT, :WIDTH]
    for x, y, r in LAMPS:
        rgb[np.hypot(xx - x, yy - y) <= r] = 255
    x0, y0, x1, y1 = WINDOW
    rgb[y0:y1, x0:x1] = 255
    rgb[y0:y1, COLUMN-MULLION:COLUMN+MULLION] = 40
    rgb[(y0+y1)//2-MULLION:(y0+y1)//2+MULLION, x0:x1] = 40
    return rgb.tobytes()


@walkthrough('Prepare the website lamp scene', role='test')
def website_scene(camera, guide):
    camera.return_to_shooting()
    data = _website_scene_rgb()
    with guide.fixture('A lamp scene: three lamps above a lit window on a dark field'):
        camera.set_scene_rgb(WIDTH, HEIGHT, data)
    guide.report['lamp_scene'] = dict(width=WIDTH, height=HEIGHT, lamps=LAMPS, window=WINDOW,
                                      gray_x=GRAY_X, sha256=sha256(data).hexdigest())
    settle_exposure(camera)
    manual_focus(camera, guide)


def _caption(item, index):
    if item == 'halation_strength_item':
        strength = STRENGTHS[index]
        return 'OFF' if strength == 'OFF' else f'{strength} · WARM · REALISTIC'
    if item == 'halation_color_item':
        return f'MEDIUM · {COLORS[index]} · REALISTIC'
    if item == 'halation_size_item':
        return f'MEDIUM · WARM · {SIZES[index]}'
    raise ValueError(f'Unknown HALATION photo setting: {item}')


def _in_menu_order(guide, item, count):
    """Show the kept photographs in the menu's option order, not recording order."""
    order = [_caption(item, index) for index in range(count)]
    guide.report['kept_photos'].sort(key=lambda entry: order.index(entry['label']))


def _select_value(camera, guide, item, index, value, symbol, setting):
    """Commit one card setting through the native menu and check its result."""
    apply_menu_choice(camera, guide, item, index, value,
                      row_step=False, choice_step=False, capture_commit=False)

    def verify(camera, guide):
        camera.wait_until(lambda: menu._saved(camera, setting) == value.lower(),
                          f'{setting.upper()} {value} saved', seconds=10)
        with guide.step(f'Confirm HALATION {setting.upper()} {value}'):
            assert camera.word(symbol) == index
            assert menu._saved(camera, setting) == value.lower()

    camera.verify_option(item, index, verify)


def _assert_fixed(camera, guide, settings):
    with guide.step('Confirm the fixed HALATION settings'):
        for setting, symbol, index, value in settings:
            assert camera.word(symbol) == index
            assert menu._saved(camera, setting) == value.lower()


def _keep_option(camera, guide, item, index, value, symbol, setting):
    """Take, verify and keep one JPEG after a native option commit."""
    apply_menu_choice(camera, guide, item, index, value,
                      row_step=False, choice_step=False, capture_commit=False)

    def verify(camera, guide):
        camera.wait_until(lambda: menu._saved(camera, setting) == value.lower(),
                          f'{setting.upper()} {value} saved', seconds=10)
        camera.return_to_shooting()
        assert camera.word(symbol) == index
        photo = camera.take_photo()
        label = _caption(item, index)
        keep_photo(camera, photo, label)
        with guide.step(f'View the photograph labeled {label}'):
            menu._show_photo(camera, photo)
            assert camera.word(symbol) == index
        menu._shooting(camera)

    camera.verify_option(item, index, verify)


@walkthrough('Photograph every halation strength on the website lamp scene',
             start_from=website_scene,
             role='hero', hero=ref(menu='halation_strength_item'))
def halation_strength(camera, guide):
    _assert_fixed(camera, guide, (
        ('color', 'halation_color', 0, 'WARM'),
        ('size', 'halation_size', 0, 'REALISTIC'),
    ))
    # Leave OFF before selecting it so the camera records a native commit.
    for index in (1, 0, 2, 3, 4):
        _keep_option(camera, guide, 'halation_strength_item', index,
                     STRENGTHS[index], 'halation_strength', 'strength')
    _in_menu_order(guide, 'halation_strength_item', len(STRENGTHS))


@walkthrough('Photograph every halation color on the website lamp scene',
             start_from=website_scene,
             role='hero', hero=ref(menu='halation_color_item'))
def halation_color(camera, guide):
    _select_value(camera, guide, 'halation_strength_item', 2, 'MEDIUM',
                  'halation_strength', 'strength')
    _assert_fixed(camera, guide, (('size', 'halation_size', 0, 'REALISTIC'),))
    # Leave WARM before selecting it so the camera records a native commit.
    for index in (1, 0, 2):
        _keep_option(camera, guide, 'halation_color_item', index,
                     COLORS[index], 'halation_color', 'color')
    _in_menu_order(guide, 'halation_color_item', len(COLORS))


@walkthrough('Photograph every halation size on the website lamp scene',
             start_from=website_scene,
             role='hero', hero=ref(menu='halation_size_item'))
def halation_size(camera, guide):
    _select_value(camera, guide, 'halation_strength_item', 2, 'MEDIUM',
                  'halation_strength', 'strength')
    _assert_fixed(camera, guide, (('color', 'halation_color', 0, 'WARM'),))
    # Leave REALISTIC before selecting it so the camera records a native commit.
    for index in (1, 2, 0):
        _keep_option(camera, guide, 'halation_size_item', index,
                     SIZES[index], 'halation_size', 'size')
    _in_menu_order(guide, 'halation_size_item', len(SIZES))
