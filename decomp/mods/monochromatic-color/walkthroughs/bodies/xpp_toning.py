"""MONOCHROMATIC COLOR on a 24 MP X-Processor Pro body (X-T20, X-T2): every WARM-COOL value on
MONOCHROME and every MAGENTA-GREEN value on ACROS, chosen through native input, then a gray scene
is shot. tone-effects' still pass reports the shot (monochrome, toning applied, no error), and the
JPEG's flat gray center leans the way the value does."""
from io import BytesIO

import numpy as np
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.target import stock_setting_ids

WIDTH, HEIGHT, GRAY = 1536, 1024, 128
TONED = 1 << 2                 # tone_effects_last_applied: MONOCHROMATIC COLOR toned the shot
# A tint smaller than this (8-bit levels between channels) counts as neutral; +-1 step
# is not required to clear it.
LEAN = 1.5

# FILM SIMULATION's table opens MONOCHROME (row 0x7) and ACROS (row 0xf) as child tables of their
# filter variants; 0x8 and 0x10 are the unfiltered ones. Same keys on the X-T20 2.11 and X-T2 4.41
# (RECMENU_FSIM_TBL, _FSIM_MONO_TBL, _FSIM_ACROS_TBL).
FILMS = {'MONOCHROME': (0x7, 0x8), 'ACROS': (0xf, 0x10)}

AXES = {
    'warm_cool': dict(item='monochromatic_warm_cool_item', name='WARM-COOL', films=('MONOCHROME',),
                      symbol='tone_wc', lean=lambda rgb: rgb[0] - rgb[2]),
    'magenta_green': dict(item='monochromatic_magenta_green_item', name='MAGENTA-GREEN', films=('ACROS',),
                          symbol='tone_mg', lean=lambda rgb: rgb[1] - (rgb[0] + rgb[2]) / 2),
}
# Every value, -9..+9, in runs short enough for one guide each.
RUNS = ((-9, -8, -7), (-6, -5, -4), (-3, -2, -1), (0, 1, 2, 3), (4, 5, 6), (7, 8, 9))


def label(value):
    return f'{value:+d}' if value else '0'


def _signed(camera, name):
    word = camera.word(camera.symbols[name])
    return word - (1 << 32) if word >> 31 else word


def _gray_scene(camera, guide):
    # Gray bars give the shot detail; the center half is flat mid gray.
    luma = np.tile(np.repeat(np.array([40, 90, 160, 220], np.uint8), 64), WIDTH // 256 + 1)[:WIDTH]
    rgb = np.repeat(np.broadcast_to(luma, (HEIGHT, WIDTH))[..., None], 3, axis=2).copy()
    rgb[HEIGHT // 4:3 * HEIGHT // 4, WIDTH // 4:3 * WIDTH // 4] = GRAY
    with guide.fixture('Gray bars around a flat mid-gray center'):
        camera.set_scene_rgb(WIDTH, HEIGHT, rgb.tobytes())


def _film(camera, guide, film):
    setting = stock_setting_ids(camera.catalog.firmware_id)['UI_SETP_FILM_SIM']
    route = camera.catalog.data['native_menu']['settings'][str(setting)]
    parent, key = FILMS[film]
    camera.return_to_shooting()
    with guide.step(f'Choose FILM SIMULATION {film}'):
        camera.change_stock_setting(setting, key, **route, allow_current=True, parent_key=parent)
    camera.return_to_shooting()


def _center_rgb(camera, photo):
    with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
        image.draft('RGB', (image.width // 8, image.height // 8))
        rgb = np.asarray(image.convert('RGB'), dtype=float)
    h, w = rgb.shape[:2]
    return rgb[3 * h // 8:5 * h // 8, 3 * w // 8:5 * w // 8].reshape(-1, 3).mean(axis=0)


def _toning(axis, values):
    spec = AXES[axis]

    @still_capture_inputs
    @walkthrough(f'Shoot {spec["name"]} ' + ', '.join(label(v) for v in values) + f' on {spec["films"][0]}')
    def run(camera, guide):
        with guide.step('Set the focus switch to MF'):
            camera.set_focus_mode('mf')
        camera.prepare_still_capture()
        _gray_scene(camera, guide)
        _film(camera, guide, spec['films'][0])
        results = {}
        for value in values:
            camera.return_to_shooting()
            with guide.step(f'Choose {spec["name"]} {label(value)}'):
                camera.open_menu_item(ref(menu=spec['item']))
                select_choice(camera, value + 9)
            camera.press('menu')

            def verify(camera, guide, value=value):
                before = camera.word(camera.symbols['tone_effects_shots'])
                camera.return_to_shooting()
                with guide.step(f'Take a photograph with {spec["name"]} {label(value)}'):
                    assert _signed(camera, spec['symbol']) == value
                    photo = camera.take_photo()
                    # With every tone effect at 0 the pass latches nothing and does not run.
                    assert camera.word(camera.symbols['tone_effects_shots']) == before + bool(value)
                    if value:
                        assert camera.word(camera.symbols['tone_effects_last_status']) == 0
                        assert camera.word(camera.symbols['tone_effects_last_mono']) == 1
                        applied = camera.word(camera.symbols['tone_effects_last_applied'])
                        assert applied & TONED, applied
                    lean = float(spec['lean'](_center_rgb(camera, photo)))
                    if abs(value) >= 2:
                        assert lean * value > 0 and abs(lean) > LEAN, (value, lean)
                    elif not value:
                        assert abs(lean) <= LEAN, lean
                results[label(value)] = dict(path=photo['path'], lean=round(lean, 2))

            camera.verify_option(spec['item'], value + 9, verify)
        guide.report['monochromatic_color'] = {axis: results}
    run.walkthrough_factory = True
    return run


for _axis in AXES:
    for _values in RUNS:
        _name = f'{_axis}_{"m" if _values[0] < 0 else "p"}{abs(_values[0])}_{"m" if _values[-1] < 0 else "p"}{abs(_values[-1])}'
        globals()[_name] = _toning(_axis, _values)
