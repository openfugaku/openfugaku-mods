"""HALATION > STRENGTH, COLOR and SIZE, every option applied through native input
and checked on the saved JPEG of a lamp scene and in FUJIMOD/SETTINGS.JSN."""
from hashlib import sha256
from io import BytesIO

import numpy as np
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.developed_effects import settle_exposure
from tools.walkthroughs.photos import latest_saved_photo
from tools.walkthroughs.per_theme import for_each_theme
from tools.walkthroughs.drive import hold_burst, select_burst_drive
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs import saved_settings
from tools.walkthroughs.films.catalog import fresh_photo_dimensions
from tools.walkthroughs.target import firmware_id

STRENGTHS = ('OFF', 'WEAK', 'MEDIUM', 'STRONG', 'ULTRA')
COLORS = ('WARM', 'NEUTRAL', 'RED')
SIZES = ('REALISTIC', 'MEDIUM', 'LARGE')
WIDTH, HEIGHT = fresh_photo_dimensions(firmware_id())
# Lamp scene: lamps on a dark field (left), a mid-gray field (right) so
# exposure stays near normal. Lamps (x, y, radius), in scene pixels.
LAMPS = ((900, 900, 25), (1800, 1500, 60), (1100, 2300, 12))
GRAY_X = 3000
RING = (10, 200)                 # px outside a lamp's edge
CONTINUOUS_DRIVE = 1
SAVED_DEFAULTS = {'strength': 'off', 'color': 'warm', 'size': 'realistic'}
NEAR = (10, 60)                  # px outside a lamp's edge: where the REALISTIC glow is
FAR = (100, 200)                 # px outside a lamp's edge: only a wide glow reaches
HALATION = 'halation_item'        # the row's record on the FILM EFFECTS page


def _lamp_scene(camera, guide):
    rgb = np.full((HEIGHT, WIDTH, 3), 8, np.uint8)
    rgb[:, GRAY_X:] = 110
    for x, y, r in LAMPS:
        left, right = max(0, x-r), min(WIDTH, x+r+1)
        top, bottom = max(0, y-r), min(HEIGHT, y+r+1)
        yy, xx = np.ogrid[top:bottom, left:right]
        rgb[top:bottom, left:right][np.hypot(xx - x, yy - y) <= r] = 255
    data = rgb.tobytes()
    with guide.fixture('A lamp scene: three lamps on a dark field beside a gray field'):
        camera.set_scene_rgb(WIDTH, HEIGHT, data)
    guide.report['lamp_scene'] = dict(width=WIDTH, height=HEIGHT, lamps=LAMPS, gray_x=GRAY_X,
                                      sha256=sha256(data).hexdigest())


def _planes(camera, photo):
    path = photo['path']
    store = camera.photo_store
    payload = store.get(path).payload if path in store else camera.card_file(path)
    with Image.open(BytesIO(payload)) as image:
        assert image.size == (WIDTH, HEIGHT), image.size
        # Measure the JPEG's stored planes. Decoding through RGB first clips
        # chroma in dark pixels and rounds it again on conversion to YCbCr;
        # raising only Y can then appear to change Cr-Cb by nearly one code.
        image.draft('YCbCr', image.size)
        assert image.mode == 'YCbCr', image.mode
        return np.asarray(image)


def _show_photo(camera, photo):
    playback = camera.enter_playback(photo)
    assert playback['path'] == photo['path']
    assert tuple(playback['dimensions']) == (WIDTH, HEIGHT)
    assert playback['decoder'] and playback['resize'] and playback['main']


def _shooting(camera):
    camera.half_press_shutter()
    camera.return_to_shooting()


def _rings(planes, ring=RING):
    """Mean Y, Cb and Cr in the ring around each lamp."""
    out = []
    for x, y, r in LAMPS:
        reach = r + ring[1]
        left, right = max(0, x-reach), min(WIDTH, x+reach+1)
        top, bottom = max(0, y-reach), min(HEIGHT, y+reach+1)
        yy, xx = np.ogrid[top:bottom, left:right]
        d = np.hypot(xx - x, yy - y) - r
        inside = (d > ring[0]) & (d <= ring[1])
        out.append(planes[top:bottom, left:right][inside].mean(axis=0))
    return np.array(out)


def _added(rings, reference):
    """Ring luma and red (Cr - Cb) added over the OFF reference, per lamp."""
    d = rings - reference
    return dict(luma=[round(float(v), 3) for v in d[:, 0]],
                red=[round(float(v), 3) for v in d[:, 2] - d[:, 1]])


def _saved(camera, key):
    section = saved_settings.section(camera, 'halation', {})
    if section is None:
        return None
    return section.get(key, SAVED_DEFAULTS[key])


def _view_row(camera, guide, shown, *, strength=None):
    with guide.step(f'View HALATION {shown}'):
        camera.select_menu_item(ref(menu=HALATION))
        # A declared row is published by its record's key.
        record = camera.inventory.items[camera.symbols[HALATION]]
        assert camera.menu()['selected_item']['value'] == record['key']
        if strength is not None:
            assert camera.word('halation_strength') == strength


def _shots(camera):
    return camera.word(camera.symbols['halation_shots'])


def _prepare_scene(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    _lamp_scene(camera, guide)
    camera.return_to_shooting()
    # The first shot after the scene changes is exposed before AE settles
    # (its lamp rings measured 37 levels darker than later OFF shots): let
    # live view level it off instead of spending a capture on it.
    settle_exposure(camera)


def _reference_rings(camera, guide):
    _prepare_scene(camera, guide)
    photo = camera.take_photo()
    with guide.step('View a photograph of the lamps with HALATION OFF'):
        rings = _rings(_planes(camera, photo))
    return photo['path'], rings


@walkthrough('Prepare the halation lamp scene and OFF reference', role='test')
def halation_reference(camera, guide):
    path, rings = _reference_rings(camera, guide)
    guide.report['halation_reference'] = dict(path=path, rings=rings.tolist())
    camera.return_to_shooting()


def _verify_strengths(camera, guide, indices, rings):
    """Choose every strength and check its lamp-ring result in the saved JPEG."""
    # A choice commits only when it changes the value: leave OFF first.
    for index in indices:
        label = STRENGTHS[index]
        apply_menu_choice(camera, guide, 'halation_strength_item', index, label)

        def verify(camera, guide, index=index, label=label):
            _view_row(camera, guide, label, strength=index)
            camera.return_to_shooting()
            shots = _shots(camera)
            photo = camera.take_photo()
            with guide.step(f'View the photograph with halation {label}'):
                _show_photo(camera, photo)
                rings[label] = _rings(_planes(camera, photo))
                if index:
                    assert _shots(camera) == shots + 1, 'one halation pass per shot'
                    assert camera.word(camera.symbols['halation_last_status']) == 0
                    assert camera.word(camera.symbols['halation_last_lit']) > 0
                else:
                    # OFF returns before reading the plane: the engine never runs.
                    assert _shots(camera) == shots, 'OFF never runs the engine'
            _shooting(camera)
            camera.wait_until(lambda: _saved(camera, 'strength') == label.lower(),
                              f'STRENGTH {label} saved', seconds=10)
        camera.verify_option('halation_strength_item', index, verify)


def _check_strengths(guide, rings, labels):
    """Ring luma and red over OFF rise with each measured strength."""
    # The 60px lamp has a measurable WEAK ring; keep all lamps in the report.
    # The smallest lamp's WEAK change is below JPEG/exposure noise.
    over_off = {label: _added(rings[label], rings['OFF']) for label in labels}
    guide.report['halation_rings'] = dict(over_off=over_off)
    lamp = 1
    values = [over_off[label]['luma'][lamp] for label in labels]
    assert 0.1 < values[0] and all(a < b for a, b in zip(values, values[1:])), (lamp, over_off)
    assert all(over_off[label]['red'][lamp] > 0 for label in labels), ('WARM is red', over_off)


@still_capture_inputs
@walkthrough('Choose the halation strength')
def halation_strength(camera, guide):
    # The OFF shot in the sequence is the reference: no separate photograph.
    _prepare_scene(camera, guide)
    rings = {}
    _verify_strengths(camera, guide, (1, 0, 2), rings)
    _check_strengths(guide, rings, ('WEAK', 'MEDIUM'))


@still_capture_inputs
@walkthrough('Choose the stronger halation strengths')
def halation_strength_high(camera, guide):
    _, reference = _reference_rings(camera, guide)
    rings = {'OFF': reference}
    _verify_strengths(camera, guide, (3, 4), rings)
    _check_strengths(guide, rings, ('STRONG', 'ULTRA'))


def _color_shot(camera, guide, index, label, reference, added):
    apply_menu_choice(camera, guide, 'halation_color_item', index, label)

    def verify(camera, guide, index=index, label=label):
        _view_row(camera, guide, 'ULTRA')
        camera.return_to_shooting()
        photo = camera.take_photo()
        with guide.step(f'View the photograph with {label} halation'):
            _show_photo(camera, photo)
            added[label] = _added(_rings(_planes(camera, photo), NEAR), reference)
            assert min(added[label]['luma']) > 0.1, added
        _shooting(camera)
        camera.wait_until(lambda: _saved(camera, 'color') == label.lower(),
                          f'COLOR {label} saved', seconds=10)
    camera.verify_option('halation_color_item', index, verify)


@still_capture_inputs
@walkthrough('Choose the halation color', start_from=halation_reference)
def halation_color(camera, guide):
    photo = latest_saved_photo(camera, strict=True)
    replayed = guide.report.get('halation_reference')
    if replayed is not None:
        assert replayed['path'] == photo['path'], (replayed['path'], photo['path'])
    # The color shows in the ring the default (REALISTIC) glow covers.
    reference = _rings(_planes(camera, photo), NEAR)
    apply_menu_choice(camera, guide, 'halation_strength_item', 4, 'ULTRA')
    added = {}
    # Leave WARM first, then reselect it.
    for index in (1, 0, 2):
        _color_shot(camera, guide, index, COLORS[index], reference, added)
    guide.report['halation_rings'] = added
    for lamp in range(len(LAMPS)):
        # NEUTRAL adds light without color; WARM adds red.
        warm, neutral = added['WARM']['red'][lamp], added['NEUTRAL']['red'][lamp]
        assert warm > neutral + 3.0, added
        assert abs(neutral) < 0.25 * warm, added
        assert added['RED']['red'][lamp] > warm, added


def _size_shot(camera, guide, index, label, reference, far):
    apply_menu_choice(camera, guide, 'halation_size_item', index, label)

    def verify(camera, guide, index=index, label=label):
        _view_row(camera, guide, 'ULTRA')
        assert camera.word('halation_size') == index
        camera.return_to_shooting()
        photo = camera.take_photo()
        with guide.step(f'View the photograph with {label} halation'):
            _show_photo(camera, photo)
            planes = _planes(camera, photo)
            far[label] = _added(_rings(planes, FAR), reference['far'])['luma']
            near = _added(_rings(planes), reference['near'])['luma']
            assert min(near) > 0.1, (label, near)
        _shooting(camera)
        camera.wait_until(lambda: _saved(camera, 'size') == label.lower(),
                          f'SIZE {label} saved', seconds=10)
    camera.verify_option('halation_size_item', index, verify)


@walkthrough('Choose the halation size', start_from=halation_reference)
def halation_size(camera, guide):
    photo = latest_saved_photo(camera, strict=True)
    planes = _planes(camera, photo)
    reference = dict(near=_rings(planes), far=_rings(planes, FAR))
    apply_menu_choice(camera, guide, 'halation_strength_item', 4, 'ULTRA')
    far = {}
    # Leave REALISTIC first, then reselect it.
    for index in (1, 2, 0):
        _size_shot(camera, guide, index, SIZES[index], reference, far)
    guide.report['halation_far_luma'] = far
    lamp = 1
    # A smaller glow reaches less far from the lamp.
    assert far['LARGE'][lamp] > far['MEDIUM'][lamp] > far['REALISTIC'][lamp], far


@still_capture_inputs
@walkthrough('Shoot bursts with halation')
def continuous_drive(camera, guide):
    """Burst frames get halation as single frames do."""
    manual_focus(camera, guide)
    _lamp_scene(camera, guide)
    apply_menu_choice(camera, guide, 'halation_strength_item', 4, 'ULTRA')
    camera.return_to_shooting()
    single = _rings(_planes(camera, camera.take_photo()))
    select_burst_drive(camera, guide)
    assert input_setting(camera, 'cont_mode') == CONTINUOUS_DRIVE
    paths = hold_burst(camera, guide, 3)
    with guide.step('View the burst photographs'):
        assert camera.word(camera.symbols['halation_last_status']) in (0, 3)
        for path in paths:
            burst = _rings(_planes(camera, dict(path=path)))
            assert np.abs(single[:, 0] - burst[:, 0]).max() < 0.5, (single, burst, path)


for_each_theme(halation_strength)
for_each_theme(halation_color)
for_each_theme(halation_size)
