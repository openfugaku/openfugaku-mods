"""MONOCHROMATIC COLOR: every WARM-COOL value on MONOCHROME and every MAGENTA-GREEN value on
ACROS, applied through native input and checked in the still's hue-stage words, the saved
JPEG of a gray scene and FUJIMOD/SETTINGS.JSN; untinted on a color film, where Focalized UI's
SHOOTING MENU leaves the row out and a stock-drawn menu grays it."""
from io import BytesIO

import numpy as np
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.films.choices import choose_film, film_setting
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs import saved_settings

MONOCHROME, ACROS, PROVIA = 7, 20, 0           # native film values
STEPS = tuple(range(-9, 10))                     # choice index = value + 9
STEP = 10                                        # hue-stage vector units per step
ENABLE, VECTOR = 0xfff44500, 0xfff4454c
STAGE_BIT = 0x1000
WIDTH, HEIGHT, GRAY = 4896, 3264, 128
DISABLED = 2
# No hidden films: hide-films hides stock MONOCHROME by default where ACROS exists.
ALL_FILMS = card_files({'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n'})


def label(value):
    return f'{value:+d}' if value else '0'


def _film(camera, guide, value):
    films = catalog(camera).films
    choose_film(camera, guide, next(i for i, film in enumerate(films) if film.value == value))
    camera.return_to_shooting()


def _gray_scene(camera, guide):
    # Gray bars give the shot detail; the center half is flat mid gray.
    luma = np.tile(np.repeat(np.array([40, 90, 160, 220], np.uint8), 64), WIDTH // 256 + 1)[:WIDTH]
    rgb = np.repeat(np.broadcast_to(luma, (HEIGHT, WIDTH))[..., None], 3, axis=2).copy()
    rgb[HEIGHT // 4:3 * HEIGHT // 4, WIDTH // 4:3 * WIDTH // 4] = GRAY
    with guide.fixture('Gray bars around a flat mid-gray center'):
        camera.set_scene_rgb(WIDTH, HEIGHT, rgb.tobytes())


def _mean_rgb(camera, photo):
    with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
        image.draft('RGB', (WIDTH // 8, HEIGHT // 8))
        rgb = np.asarray(image.convert('RGB'), dtype=float)
    h, w = rgb.shape[:2]
    return rgb[3 * h // 8:5 * h // 8, 3 * w // 8:5 * w // 8].reshape(-1, 3).mean(axis=0)


def _saved(camera, key):
    section = saved_settings.section(camera, 'monochromatic-color', {})
    if section is None:
        return None
    return section.get(key, 0)


def _shoot(camera):
    """The photograph's mean RGB and its still's FFF44500 / FFF4454c words."""
    camera.return_to_shooting()
    photo = camera.take_photo()
    start, = camera.guide.report['capture_still_starts'][-1]
    words = {int(address, 16): word for address, word in start.items()}
    return _mean_rgb(camera, photo), words


def vector(cr, cb):
    return (cr & 0x1fff) | (cb & 0x1fff) << 16


AXES = {
    'warm_cool': ('monochromatic_warm_cool_item', 'WARM-COOL', MONOCHROME, lambda rgb: rgb[0] - rgb[2]),
    'magenta_green': ('monochromatic_magenta_green_item', 'MAGENTA-GREEN', ACROS,
                      lambda rgb: rgb[1] - (rgb[0] + rgb[2]) / 2),
}


def setup(key):
    """The axis's film over the gray scene; each value's guide resumes from here."""
    item, name, film, _ = AXES[key]

    @ALL_FILMS
    @still_capture_inputs
    @walkthrough(f'Shoot {"MONOCHROME" if film == MONOCHROME else "ACROS"} for {name}')
    def run(camera, guide):
        manual_focus(camera, guide)
        camera.prepare_still_capture()
        _gray_scene(camera, guide)
        _film(camera, guide, film)
    run.walkthrough_factory = True
    return run


def value_guide(key, value, start):
    """One value of one axis, applied, shot and checked; the tint's sign follows
    the value (R - B for warm, green over magenta)."""
    item, name, _, tint = AXES[key]
    index = value + 9

    @still_capture_inputs
    @walkthrough(f'Tone photographs {name} {label(value)}', start_from=start)
    def run(camera, guide):
        # 0 is the default: move away first, then reselect it for a native commit.
        for step in ((1, 0) if value == 0 else (value,)):
            apply_menu_choice(camera, guide, item, step + 9, label(step))

        def verify(camera, guide):
            rgb, words = _shoot(camera)
            with guide.step(f'View the photograph with {name} {label(value)}'):
                measured = float(tint(rgb))
                guide.report['tint'] = dict(rgb=[round(float(c), 2) for c in rgb], tint=round(measured, 2),
                                            enable=hex(words[ENABLE]), vector=hex(words[VECTOR]))
                if value:
                    wc, mg = (value, 0) if key == 'warm_cool' else (0, value)
                    assert words[ENABLE] & STAGE_BIT, hex(words[ENABLE])
                    assert words[VECTOR] & 0x1fff1fff == vector(STEP * (wc - mg), -STEP * (wc + mg)), hex(words[VECTOR])
                    # The tint follows the sign and grows with the value.
                    assert measured * value > 1.0 + 0.5 * (abs(value) - 1), (value, rgb)
                else:
                    assert not words[ENABLE] & STAGE_BIT, hex(words[ENABLE])
                    assert abs(measured) <= 1.0, rgb
            camera.wait_until(lambda: _saved(camera, key) == value, f'{name} {label(value)} saved', seconds=10)
        camera.verify_option(item, index, verify)
    run.walkthrough_factory = True
    return run


warm_cool_setup = setup('warm_cool')
magenta_green_setup = setup('magenta_green')
for _key, _start in (('warm_cool', warm_cool_setup), ('magenta_green', magenta_green_setup)):
    for _value in STEPS:
        globals()[f'{_key}_{"m" if _value < 0 else "p"}{abs(_value)}'] = value_guide(_key, _value, _start)
del _key, _start, _value


@ALL_FILMS
@still_capture_inputs
@walkthrough('MONOCHROMATIC COLOR is grayed for color films')
def color_film(camera, guide):
    """A toning set on MONOCHROME is kept but unavailable and unused on PROVIA."""
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    _gray_scene(camera, guide)
    camera.return_to_shooting()
    camera.take_photo()                          # the first shot after a scene change is exposed before AE settles
    before, _ = _shoot(camera)
    _film(camera, guide, MONOCHROME)
    apply_menu_choice(camera, guide, 'monochromatic_warm_cool_item', 9 + 9, '+9')
    _film(camera, guide, PROVIA)
    camera.select_menu_item(film_setting(camera))
    # Focalized UI's SHOOTING MENU leaves the row out for a color film
    # (focalized-ui shooting_menu.c, MonochromaticColor_arrangementStatus);
    # a stock-drawn menu lists it grayed.
    focalized = camera.menu()['owner'] == 'focalized-ui'
    shown = 'left out of SHOOTING MENU' if focalized else 'grayed'
    with guide.step(f'View MONOCHROMATIC COLOR {shown} with PROVIA'):
        camera.press('down')
        menu = camera.menu()
        # The row's key is the one the build gave the declared page.
        key = next(item['key'] for item in camera.inventory.items.values()
                   if item['name'] == 'monochromatic_color_item')
        index = next(i for i, row in enumerate(menu['raw_items']) if row['value'] == key)
        if focalized:
            assert menu['raw_items'][index]['listed_index'] is None, menu['raw_items'][index]
        else:
            assert menu['item_statuses'][index] == DISABLED, menu['item_statuses']
    rgb, words = _shoot(camera)
    with guide.step('View a PROVIA photograph of the gray scene'):
        guide.report['provia'] = dict(before=[round(float(c), 2) for c in before],
                                      rgb=[round(float(c), 2) for c in rgb], enable=hex(words[ENABLE]))
        assert not words[ENABLE] & STAGE_BIT, hex(words[ENABLE])
        # As PROVIA developed before WARM-COOL +9 was set.
        assert max(abs(rgb - before)) <= 1.0, (before, rgb)
