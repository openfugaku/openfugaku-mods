"""FILM EFFECTS > FILM BORDERS > BORDERS and STYLE, every option applied through native input
and checked on the border pixels of the saved JPEG and in FUJIMOD/SETTINGS.JSN."""
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import sys

import numpy as np
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.drive import hold_burst, select_burst_drive
from tools.walkthroughs.fixtures import ordinary_still_inputs, still_capture_inputs
from tools.walkthroughs.films.catalog import selected_photo_dimensions
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.photos import keep_photo, latest_saved_photo

from decomp.mods.lib.film_border.tests import film_border_host
from tools.walkthroughs import saved_settings
from tools.walkthroughs.stock_settings import value as stock_value

MODES = ('OFF', 'ON')
STYLES = ('35MM NEGATIVE', '35MM SLIDE', 'INSTANT', 'THIN BLACK', '35-TO-120')
STORED = ('negative', 'slide', 'instant', 'thin', 'conversion')
# The scene; a saved photograph may be its centered crop (X30 L 4:3 is 4000 x 3000),
# so border checks use the photograph's own size.
WIDTH, HEIGHT = 4896, 3264
TOLERANCE = 7                     # JPEG and chroma subsampling, per YCbCr code
CONTINUOUS_DRIVE = 1
SAVED_DEFAULTS = {'borders': 'off', 'style': 'negative'}
BORDERS = 'borders_item'          # FILM BORDERS, the row's record on the FILM EFFECTS page


def _scene(camera, guide):
    """A horizontal ramp with three solid patches: the picture is never a
    border color, and its mean is stable across shots."""
    ramp = np.linspace(40, 200, WIDTH)[None, :, None]*np.ones((HEIGHT, 1, 3))
    rgb = ramp.astype(np.uint8)
    for x, y, color in ((900, 700, (200, 40, 40)), (2400, 1600, (40, 160, 60)), (3800, 2400, (40, 60, 200))):
        rgb[y:y+500, x:x+500] = color
    data = rgb.tobytes()
    with guide.fixture('A picture: a gray ramp with a red, a green and a blue patch'):
        camera.set_scene_rgb(WIDTH, HEIGHT, data)
    guide.report['scene'] = dict(width=WIDTH, height=HEIGHT, sha256=sha256(data).hexdigest())


def _planes(camera, photo):
    payload = photo.get('_payload') or camera.card_file(photo['path'])
    with Image.open(BytesIO(payload)) as image:
        assert image.size == selected_photo_dimensions(camera), image.size
        image.draft('YCbCr', image.size)
        assert image.mode == 'YCbCr', image.mode
        return np.asarray(image, dtype=float)


def _show_photo(camera, photo):
    playback = camera.enter_playback(photo)
    assert playback['path'] == photo['path']
    assert tuple(playback['dimensions']) == selected_photo_dimensions(camera)


def _shooting(camera):
    camera.half_press_shutter()
    camera.return_to_shooting()


def _ycc(word, shift):
    return np.array([word & 255, word >> 16 & 255, word >> 24 & 255], float)


def _close(planes, x, y, word):
    got, want = planes[y, x], _ycc(word, 0)
    assert np.abs(got-want).max() <= TOLERANCE, ((x, y), got, want)


def assert_frame(planes, style, reference=None):
    """The saved photograph's border pixels of one style, from the library's
    own layout at this size. The reference (the same picture unframed) is
    needed for 35-TO-120, which is drawn over the picture."""
    HEIGHT, WIDTH = planes.shape[:2]
    status, l = film_border_host.layout(film_border_host.build(), style, WIDTH, HEIGHT)
    assert status == 0
    if l.bleed:
        assert reference is not None
        # Nothing is a border: the corners and edges are the picture.
        for x, y in ((8, 8), (WIDTH-9, 8), (8, HEIGHT-9), (WIDTH-9, HEIGHT-9), (4, HEIGHT//2), (WIDTH-5, HEIGHT//2),
                     (WIDTH//2, 4), (WIDTH//2, HEIGHT-5)):
            assert np.abs(planes[y, x]-reference[y, x]).max() <= TOLERANCE, ('the picture reaches the edge', x, y)
    else:
        # Corners and the middle of each border.
        for x, y in ((8, 8), (WIDTH-9, 8), (8, HEIGHT-9), (WIDTH-9, HEIGHT-9),
                     (WIDTH//2, 4), (WIDTH//2, HEIGHT-5), (4, HEIGHT//2), (WIDTH-5, HEIGHT//2)):
            if style in (film_border_host.NEGATIVE, film_border_host.SLIDE) and (y <= l.hole_y+l.hole_h or y >= HEIGHT-l.hole_y-l.hole_h) \
                    and 4 < y < HEIGHT-5 and x > l.left:
                continue            # a perforation may lie there
            _close(planes, x, y, l.ground)
    if l.holes:
        for hole in (0, l.hole_count//2, l.hole_count-1):
            cx = l.hole_x+hole*l.hole_pitch+l.hole_w//2
            for cy in (l.hole_y+l.hole_h//2, HEIGHT-l.hole_y-l.hole_h//2):
                _close(planes, cx, cy, l.hole_color)
        if l.bleed:
            # Translucent print in the bottom rebate: the picture changes toward cream where the letters are.
            zone = (slice(HEIGHT-l.hole_y, HEIGHT), slice(l.text_x, WIDTH-l.text_x))
            moved = np.abs(planes[zone]-reference[zone]).max(axis=2) > 2*TOLERANCE
            assert moved.sum() > 2000, ('edge printing', int(moved.sum()))
        else:
            top = HEIGHT-l.text_bottom-7*l.text_scale
            zone = (slice(top, top+7*l.text_scale), slice(l.text_x, l.text_x+l.text_limit*6*l.text_scale))
            # Edge printing: ink-colored pixels in the bottom band's printing box.
            near = np.abs(planes[zone]-_ycc(l.ink, 0)).max(axis=2) <= 2*TOLERANCE
            assert near.sum() > 200, ('edge printing', int(near.sum()))
    return l


def _interior_matches(planes, reference, l):
    HEIGHT, WIDTH = planes.shape[:2]
    inner = (slice(l.top+16, HEIGHT-l.bottom-16), slice(l.left+16, WIDTH-l.right-16))
    difference = np.abs(planes[inner]-reference[inner]).mean()
    assert difference < 3.0, ('the picture inside the frame is unchanged', difference)


def _saved(camera, key):
    section = saved_settings.section(camera, 'film-borders', {})
    if section is None:
        return None
    return section.get(key, SAVED_DEFAULTS[key])


def _view_row(camera, guide, shown, *, style=None):
    with guide.step(f'View FILM BORDERS {shown}'):
        camera.select_menu_item(ref(menu=BORDERS))
        camera.press('down')
        camera.press('up')
        # A declared row is published by its record's key.
        record = camera.inventory.items[camera.symbols[BORDERS]]
        assert camera.menu()['selected_item']['value'] == record['key']
        if style is not None:
            assert camera.word(camera.symbols['borders_enabled']) == 1
            assert camera.word(camera.symbols['borders_style']) == style


def _shots(camera):
    return camera.word(camera.symbols['borders_shots'])


def _reference(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    _scene(camera, guide)
    camera.return_to_shooting()
    camera.take_photo()
    photo = camera.take_photo()
    with guide.step('View a photograph with FILM BORDERS OFF'):
        return _planes(camera, photo)


@ordinary_still_inputs
@walkthrough('Prepare the film borders scene and OFF reference', role='test')
def borders_reference(camera, guide):
    _reference(camera, guide)
    camera.return_to_shooting()


@still_capture_inputs
@walkthrough('Turn film borders on and off', role='hero', hero=ref(menu='borders_enabled_item'))
def borders_enabled(camera, guide):
    reference = _reference(camera, guide)
    # A choice commits only when it changes the value: leave OFF first.
    for index in (1, 0):
        label = MODES[index]
        apply_menu_choice(camera, guide, 'borders_enabled_item', index, label)

        def verify(camera, guide, index=index, label=label):
            _view_row(camera, guide, label)
            camera.return_to_shooting()
            shots = _shots(camera)
            photo = camera.take_photo()
            keep_photo(camera, photo, label)
            with guide.step(f'View the photograph with BORDERS {label}'):
                _show_photo(camera, photo)
                planes = _planes(camera, photo)
                if index:
                    assert _shots(camera) == shots+1, 'one frame per shot'
                    assert camera.word(camera.symbols['borders_last_status']) == 0
                    _interior_matches(planes, reference, assert_frame(planes, film_border_host.NEGATIVE))
                else:
                    assert _shots(camera) == shots, 'OFF never reaches the pass'
                    assert np.abs(planes-reference).mean() < 3.0, 'OFF leaves the photograph alone'
            _shooting(camera)
            camera.wait_until(lambda: _saved(camera, 'borders') == label.lower(),
                              f'BORDERS {label} saved', seconds=10)
        camera.verify_option('borders_enabled_item', index, verify)


def _styles(camera, guide, indices, reference=None, *, photo_styles=None):
    """Apply each style, photograph selected styles and read each saved value."""
    if reference is None:
        reference = _reference(camera, guide)
    if photo_styles is None:
        photo_styles = set(indices)
    else:
        photo_styles = set(photo_styles)
    if not photo_styles <= set(indices):
        raise ValueError('Photographed styles must be selected by this guide')
    apply_menu_choice(camera, guide, 'borders_enabled_item', 1, 'ON')
    framed = {}
    for index in indices:
        label = STYLES[index]
        apply_menu_choice(camera, guide, 'borders_style_item', index, label)

        def verify(camera, guide, index=index, label=label):
            _view_row(camera, guide, label, style=index)
            camera.return_to_shooting()
            if index in photo_styles:
                photo = camera.take_photo()
                keep_photo(camera, photo, label)
                with guide.step(f'View the photograph with the {label} frame'):
                    _show_photo(camera, photo)
                    planes = _planes(camera, photo)
                    assert camera.word(camera.symbols['borders_last_style']) == index
                    assert camera.word(camera.symbols['borders_last_status']) == 0
                    _interior_matches(planes, reference, assert_frame(planes, index, reference))
                    framed[index] = planes
                _shooting(camera)
            camera.wait_until(lambda: _saved(camera, 'style') == STORED[index],
                              f'STYLE {label} saved', seconds=10)
        camera.verify_option('borders_style_item', index, verify)
    return reference, framed


# Two guides, each inside the 60 CPU-second limit: FILM BORDERS opens one
# level deeper since it moved to the FILM EFFECTS page.
@still_capture_inputs
@walkthrough('Choose the film border style')
def borders_style(camera, guide):
    # NEGATIVE is the default style: leave it first.
    reference, framed = _styles(camera, guide, (1, 2, 4))
    with guide.step('Compare 35-TO-120 with the other styles'):
        for other in (1, 2):
            difference = np.abs(framed[4]-framed[other]).mean()
            assert difference > 1.0, (STYLES[other], 'differs from 35-TO-120', difference)
        # The left and right edges stay picture.
        assert np.abs(framed[4][HEIGHT//2-200:HEIGHT//2+200, :40]-reference[HEIGHT//2-200:HEIGHT//2+200, :40]).mean() < 3.0


@still_capture_inputs
@walkthrough('Choose the thin black and 35 mm negative film borders')
def borders_style_thin(camera, guide):
    # Leave the default NEGATIVE for THIN BLACK, then choose NEGATIVE again.
    _, framed = _styles(camera, guide, (3, 0))
    with guide.step('Compare THIN BLACK with 35MM NEGATIVE'):
        assert np.abs(framed[3]-framed[0]).mean() > 1.0, 'THIN BLACK differs from 35MM NEGATIVE'


@still_capture_inputs
@walkthrough('Shoot bursts with film borders')
def continuous_drive(camera, guide):
    """Burst frames get the frame as single frames do."""
    manual_focus(camera, guide)
    _scene(camera, guide)
    apply_menu_choice(camera, guide, 'borders_enabled_item', 1, 'ON')
    camera.return_to_shooting()
    single = _planes(camera, camera.take_photo())
    l = assert_frame(single, film_border_host.NEGATIVE)
    select_burst_drive(camera, guide)
    assert stock_value(camera, 'cont_mode') == CONTINUOUS_DRIVE
    paths = hold_burst(camera, guide, 3)
    with guide.step('View the burst photographs'):
        assert camera.word(camera.symbols['borders_last_status']) == 0
        for path in paths:
            assert_frame(_planes(camera, dict(path=path)), film_border_host.NEGATIVE)
