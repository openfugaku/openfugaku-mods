"""FILM EFFECTS > NEGATIVE through native input: ON saves the photograph as
the color negative of what OFF saves (lib/film-negative's model of the OFF
photograph), a standard inversion of it gives the OFF photograph back, and
the 35MM NEGATIVE frame on a negative is the clear film base."""
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import json
import sys

import numpy as np
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs, needs_built
from tools.walkthroughs.films.catalog import selected_photo_dimensions
from tools.walkthroughs.fixtures import board_profile, card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.developed_effects import RAW_QUALITIES, choose_quality, settle_exposure
from tools.walkthroughs.photos import keep_photo
from tools.walkthroughs.target import firmware_id
from tools.walkthroughs.teleconverter import FOCAL_LENGTHS, NATIVE_SIZE, offered
from tools.walkthroughs import saved_settings

LIB = Path(__file__).resolve().parents[2]/'lib'
from decomp.mods.lib.film_border.tests import film_border_host  # noqa: E402
from decomp.mods.lib.film_negative import model  # noqa: E402

WIDTH, HEIGHT = 4896, 3264         # the scene; saved sizes come from the photograph (X30 L 4:3: 4000 x 3000)
MODES = ('OFF', 'ON')
APPLIED = (0, 3, 4)               # with core 1, CPU0 alone, core 1 canceled at the deadline
TOLERANCE = 7                     # JPEG and chroma subsampling, per YCbCr code
ROWS = slice(None, None, 4)       # every 4th row: the checks fit the walkthrough's CPU budget
SAMPLE = (slice(None, None, 8), slice(None, None, 2))      # CIEDE2000 on every 8th row, 2nd column


def _scene(camera, guide):
    """A full-range gray ramp over a row of color patches, black and white
    blocks: auto levels find a real black and white."""
    rgb = np.empty((HEIGHT, WIDTH, 3), np.uint8)
    rgb[:HEIGHT//2] = np.linspace(0, 255, WIDTH).astype(np.uint8)[None, :, None]
    colors = ((200, 40, 40), (40, 160, 60), (40, 60, 200), (220, 180, 40), (190, 140, 120), (0, 0, 0), (255, 255, 255))
    step = WIDTH//len(colors)
    for i, color in enumerate(colors):
        rgb[HEIGHT//2:, i*step:(i+1)*step] = color
    rgb[HEIGHT//2:, len(colors)*step:] = colors[-1]
    data = rgb.tobytes()
    with guide.fixture('A picture: a gray ramp from black to white over color, black and white patches'):
        camera.set_scene_rgb(WIDTH, HEIGHT, data)
    guide.report['scene'] = dict(width=WIDTH, height=HEIGHT, sha256=sha256(data).hexdigest())


def _image(camera, photo):
    return Image.open(BytesIO(camera.photo_store.get(photo['path']).payload))


def _ycc(camera, photo, size=None):
    with _image(camera, photo) as image:
        size = size or selected_photo_dimensions(camera)
        assert image.size == size, (image.size, size)
        image.draft('YCbCr', image.size)
        assert image.mode == 'YCbCr', image.mode
        return np.asarray(image, dtype=np.uint8)


def _rgb(camera, photo):
    return camera.photo_store.get(photo['path']).rgb()


def _packed(ycc):
    """Decoded Y Cb Cr planes -> packed pairs, chroma averaged per pair."""
    out = np.empty((ycc.shape[0], ycc.shape[1]//2, 4), np.uint8)
    out[..., 0], out[..., 1] = ycc[:, 0::2, 0], ycc[:, 1::2, 0]
    c = ycc.astype(np.int32)
    out[..., 2] = (c[:, 0::2, 1]+c[:, 1::2, 1]+1) >> 1
    out[..., 3] = (c[:, 0::2, 2]+c[:, 1::2, 2]+1) >> 1
    return out


def _is_negative_of(negative, positive):
    """The saved negative against the model's negative of the saved positive
    (every 4th row): the camera negated the plane before its encode, the model
    the decoded OFF photograph, so both JPEGs' losses remain."""
    want = model.negate_packed(_packed(positive[ROWS]))
    got = _packed(negative[ROWS])
    difference = np.abs(got.astype(int)-want.astype(int))
    return float(difference.mean()), float(np.percentile(difference, 99))


def _delta_e(negative_rgb, positive_rgb, **invert):
    """CIEDE2000 of the inverted negative against the positive (SAMPLE)."""
    inverted = np.clip(np.rint(model.invert(negative_rgb[SAMPLE], **invert)*255), 0, 255)
    d = model.delta_e_2000(model.lab(positive_rgb[SAMPLE]/255.), model.lab(inverted/255.))
    return round(float(d.mean()), 3), round(float(np.percentile(d, 95)), 3)


def _quality(camera, photo):
    """The luma quantization table's first entries: the encoder's quality."""
    with _image(camera, photo) as image:
        return list(image.quantization[0][:8])


FILM = dict(base=model.film_base(), levels=model.film_levels())


def _saved(camera):
    section = saved_settings.section(camera, 'film-negative', {})
    if section is None:
        return None
    return section.get('negative', 'off')


def _reference(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    if 'jpeg_max_enabled' in camera.symbols:
        # Compare the transform at the highest linked JPEG quality so
        # quantization does not dominate the color differences.
        choose_quality(camera, guide, 'ULTRAFINE', 6, 1, raw_format=0)
        camera.return_to_shooting()
        assert camera.word('jpeg_max_enabled') == 1
    _scene(camera, guide)
    camera.return_to_shooting()
    # Let REC expose the new scene before recording the OFF reference.
    settle_exposure(camera)
    photo = camera.take_photo()
    with guide.step('View a photograph with NEGATIVE OFF'):
        return photo, _ycc(camera, photo), _rgb(camera, photo)


def _negative_option(camera, guide, index):
    positive, reference, reference_rgb = _reference(camera, guide)
    if index:
        keep_photo(camera, positive, 'OFF')
    if not index:
        # Prove OFF disables an applied and persisted ON state.
        apply_menu_choice(camera, guide, 'negative_item', 1, 'ON')
        assert camera.word(camera.symbols['negative_enabled']) == 1
        camera.return_to_shooting()
        shots = camera.word(camera.symbols['negative_shots'])
        photo = camera.take_photo()
        with guide.step('View a NEGATIVE ON photograph before turning it OFF'):
            assert camera.enter_playback(photo)['path'] == photo['path']
            assert camera.word(camera.symbols['negative_shots']) == shots+1
            assert camera.word(camera.symbols['negative_last_status']) in APPLIED
        camera.half_press_shutter()
        camera.return_to_shooting()
        camera.wait_until(lambda: _saved(camera) == 'on', 'NEGATIVE ON saved', seconds=10)
    label = MODES[index]
    apply_menu_choice(camera, guide, 'negative_item', index, label)

    def verify(camera, guide, index=index, label=label):
        camera.return_to_shooting()
        if not index:
            shots = camera.word(camera.symbols['negative_shots'])
            photo = camera.take_photo()
            camera.enter_playback(photo)
            with guide.step('NEGATIVE is OFF'):
                assert camera.word(camera.symbols['negative_enabled']) == 0
                assert camera.word(camera.symbols['negative_shots']) == shots
                assert np.abs(_ycc(camera, photo).astype(float) - reference).mean() < TOLERANCE
            camera.half_press_shutter()
            camera.return_to_shooting()
            camera.wait_until(lambda: _saved(camera) == 'off', 'NEGATIVE OFF saved', seconds=10)
            return
        shots = camera.word(camera.symbols['negative_shots'])
        photo = camera.take_photo()
        keep_photo(camera, photo, 'ON')
        with guide.step('View the photograph with NEGATIVE ON'):
            playback = camera.enter_playback(photo)
            assert playback['path'] == photo['path']
            assert camera.word(camera.symbols['negative_shots']) == shots+1, 'one negative per shot'
            status = camera.word(camera.symbols['negative_last_status'])
            assert status in APPLIED, status
            ycc, rgb = _ycc(camera, photo), _rgb(camera, photo)
            mean, p99 = _is_negative_of(ycc, reference)
            black = rgb[rgb.shape[0]//4, :32].reshape(-1, 3).mean(axis=0)      # the ramp's black end
            film, auto = _delta_e(rgb, reference_rgb, **FILM), _delta_e(rgb, reference_rgb)
            guide.report['negative'] = dict(
                status=status, core1_bands=camera.word(camera.symbols['negative_last_core1_bands']),
                difference_mean=round(mean, 3), difference_p99=round(p99, 3), black_scan_rgb=black.round(1).tolist(),
                delta_e_film_levels=film, delta_e_auto_levels=auto, luma_quantization=_quality(camera, photo),
                photo=photo['path'])
            assert mean < 1.5 and p99 < 6, ('the model\'s negative of the OFF photograph', mean, p99)
            assert black[0] > black[1]+30 and black[1] > black[2]+30, ('an orange base where the positive is black', black)
            assert film[0] < 2.5 and film[1] < 6.0, ('the film\'s levels invert it to the positive', film)
            assert auto[0] < 6.0, ('auto levels invert it to near the positive', auto)
        camera.half_press_shutter()
        camera.return_to_shooting()
        camera.wait_until(lambda: _saved(camera) == 'on', 'NEGATIVE ON saved', seconds=10)
    camera.verify_option('negative_item', index, verify)


@still_capture_inputs
@needs(ref(menu='negative_item'))
@walkthrough('Record color negatives', role='hero', hero=ref(menu='negative_item'))
def negative_enabled(camera, guide):
    _negative_option(camera, guide, 1)


@needs(ref(menu='negative_item'))
@walkthrough('Turn NEGATIVE OFF after saving ON')
def negative_disabled(camera, guide):
    _negative_option(camera, guide, 0)


@still_capture_inputs
@walkthrough('Record a color negative in a 35 mm negative frame')
def negative_frame(camera, guide):
    """NEGATIVE with BORDERS ON and the default 35MM NEGATIVE style: the
    rebate is the film base, the picture inside the negative of OFF's, and
    the base sampled on the rebate inverts the picture."""
    _, reference, reference_rgb = _reference(camera, guide)
    apply_menu_choice(camera, guide, 'negative_item', 1, 'ON')
    apply_menu_choice(camera, guide, 'borders_enabled_item', 1, 'ON')
    camera.return_to_shooting()
    photo = camera.take_photo()
    with guide.step('View the color negative in its 35 mm frame'):
        ycc = _ycc(camera, photo).astype(float)
        height, width = ycc.shape[:2]
        _, l = film_border_host.layout(film_border_host.build(), film_border_host.NEGATIVE, width, height)
        base_word = model.negate_word(0x80800000)
        want = np.array([base_word & 255, base_word >> 16 & 255, base_word >> 24], float)
        for x, y in ((8, 8), (width//2, 4), (4, height//2), (width-9, height-9)):
            assert np.abs(ycc[y, x]-want).max() <= TOLERANCE, ('the rebate is the film base', (x, y), ycc[y, x], want)
        rows, cols = slice(l.top+16, height-l.bottom-16), slice(l.left+16, width-l.right-16)
        mean, p99 = _is_negative_of(ycc[rows, cols].astype(np.uint8), reference[rows, cols])
        rgb = _rgb(camera, photo)
        rebate = rgb[8:l.top-8, l.left+8:l.left+64].reshape(-1, 3).astype(float)
        base = model.decode(np.median(rebate, axis=0)/255.)
        film = _delta_e(rgb[rows, cols], reference_rgb[rows, cols], base=base, levels=model.film_levels())
        auto = _delta_e(rgb[rows, cols], reference_rgb[rows, cols], base=base)
        guide.report['frame'] = dict(difference_mean=round(mean, 3), difference_p99=round(p99, 3),
                                     rebate_base=base.round(4).tolist(), delta_e_rebate_film_levels=film,
                                     delta_e_rebate_auto_levels=auto,
                                     borders_status=camera.word(camera.symbols['borders_last_status']),
                                     photo=photo['path'])
        assert camera.word(camera.symbols['borders_last_status']) == 0
        assert mean < 1.5 and p99 < 6, ('the picture inside the frame is the negative', mean, p99)
        assert np.allclose(base, model.film_base(), rtol=0.03), ('the rebate is the film base', base)
        assert film[0] < 2.5 and film[1] < 6.0, ('the rebate\'s base inverts the picture', film)
        assert auto[0] < 6.0, ('auto levels invert it to near the positive', auto)


@still_capture_inputs
@walkthrough('Record a color negative with FILM BORDERS OFF')
def negative_without_borders(camera, guide):
    """NEGATIVE is its own FILM EFFECTS row: with BORDERS OFF the photograph
    is the negative to its edges, and no frame is drawn."""
    _, reference, _ = _reference(camera, guide)
    apply_menu_choice(camera, guide, 'negative_item', 1, 'ON')
    camera.return_to_shooting()
    with guide.step('FILM BORDERS is OFF'):
        assert camera.word(camera.symbols['borders_enabled']) == 0
    negatives, frames = (camera.word(camera.symbols[name]) for name in ('negative_shots', 'borders_shots'))
    photo = camera.take_photo()
    with guide.step('View the color negative without a frame'):
        assert camera.word(camera.symbols['negative_shots']) == negatives+1, 'one negative per shot'
        assert camera.word(camera.symbols['negative_last_status']) in APPLIED
        assert camera.word(camera.symbols['borders_shots']) == frames, 'BORDERS OFF draws no frame'
        ycc = _ycc(camera, photo)
        mean, p99 = _is_negative_of(ycc, reference)
        edge = (slice(0, 64), slice(None))                 # where a frame's top band would be
        edge_mean, _ = _is_negative_of(ycc[edge], reference[edge])
        guide.report['without_borders'] = dict(difference_mean=round(mean, 3), difference_p99=round(p99, 3),
                                               top_edge_mean=round(edge_mean, 3), photo=photo['path'])
        assert mean < 1.5 and p99 < 6, ('the whole photograph is the negative', mean, p99)
        assert edge_mean < 2.0, ('the top edge is picture, not a rebate', edge_mean)
    camera.wait_until(lambda: _saved(camera) == 'on', 'NEGATIVE ON saved', seconds=10)


# RAW+JPEG: the camera encodes the capture's plane twice (the RAF's 1920-wide
# preview, then the JPEG); the JPEG must be the same negative a JPEG-only shot
# saves, not negated twice or partly. Both shots at a fixed manual exposure.
ZOOM_STEP = 0x688                 # ui_input_settings: DIGITAL FOCAL LENGTH 0 28mm, 1 35mm, 2 50mm
# ZOOM_STEP reads DIGITAL FOCAL LENGTH only where the stock menu offers it (TELECONVERTER); elsewhere the word at
# that address is another setting, so the shots report no focal length.
TELECONVERTER = offered()
RAW_TOLERANCE = (1.5, 10)         # mean, p99 per Y Cb Cr code: JPEG quality and encoder noise only
REPEAT = 6                        # the JPEG's encode of a plane the preview's encode negated


def _shot_ycc(camera, guide, name, upscale=True):
    from tools.walkthroughs.developed_effects import _jpeg_of
    camera.return_to_shooting()
    shots = camera.word(camera.symbols['negative_shots'])
    photo = _jpeg_of(camera, camera.take_photo())
    with guide.step(f'View the {name} color negative'):
        data = camera.card_file(photo['path'])
        (guide.output/f'{name}.jpg').write_bytes(data)
        status = camera.word(camera.symbols['negative_last_status'])
        zoom = camera.word(camera.symbols['ui_input_settings']+ZOOM_STEP) if TELECONVERTER else None
        size = NATIVE_SIZE[FOCAL_LENGTHS[zoom]] if zoom and not upscale else None
        return dict(photo=photo['path'], ycc=_ycc(camera, photo, size), passes=camera.word(camera.symbols['negative_shots'])-shots,
                    status=status, preview_age=camera.word(camera.symbols['x70_still_preview_age']),
                    zoom=zoom)


def _single_negative(camera, path):
    """The ramp's black end and the white block of a saved negative (RGB): a negative made once has
    the orange film base where the positive is black and a dense white; negated twice it has neither."""
    with _image(camera, dict(path=path)) as image:
        rgb = np.asarray(image.convert('RGB'))
    black = rgb[rgb.shape[0]//4, :32].reshape(-1, 3).mean(axis=0)
    white = rgb[3*rgb.shape[0]//4, -64:].reshape(-1, 3).mean(axis=0)
    found = dict(black_scan_rgb=black.round(1).tolist(), white_scan_rgb=white.round(1).tolist())
    assert black[0] > black[1]+30 and black[1] > black[2]+30, ('an orange base where the positive is black', found)
    assert white.mean() < black.mean()-60, ('the positive\'s white is dense on the negative', found)
    return found


@still_capture_inputs
@walkthrough('Record color negatives at a fixed exposure')
def negative_raw_ready(camera, guide):
    """1/250, F8, ISO 200 (fixed_exposure: program AE where the body has no aperture ring, as on the X30),
    MF, the ramp scene and NEGATIVE ON: the start of the RAW+JPEG guides, which shoot the same scene in FINE
    and with RAW."""
    from tools.walkthroughs.framing.exposure import fixed_exposure
    fixed_exposure(camera, guide, iso=200)
    manual_focus(camera, guide)
    _scene(camera, guide)
    apply_menu_choice(camera, guide, 'negative_item', 1, 'ON')
    camera.return_to_shooting()


def _blocks(ycc, size=16):
    """Means of size x size blocks: per-shot grain averages out, the picture stays."""
    h, w = ycc.shape[0]//size*size, ycc.shape[1]//size*size
    return ycc[:h, :w].reshape(h//size, size, w//size, size, 3).mean(axis=(1, 3))


def _raw_matches_jpeg(camera, guide, quality, focal=0, effects=(), blocks=False, tolerance=RAW_TOLERANCE,
                      upscale=True):
    from tools.walkthroughs.teleconverter import choose_focal_length
    label = RAW_QUALITIES[quality][0]
    if focal:
        choose_focal_length(camera, guide, focal)
    for item, index, value in effects:
        apply_menu_choice(camera, guide, item, index, value)
    jpeg = _shot_ycc(camera, guide, 'jpeg', upscale)
    choose_quality(camera, guide, *RAW_QUALITIES[quality])
    raw = _shot_ycc(camera, guide, 'raw_jpeg', upscale)
    if TELECONVERTER:
        assert jpeg['zoom'] == focal, ('the FINE shot at its focal length', jpeg['zoom'], focal)
    if raw['zoom'] != jpeg['zoom']:
        # Stock DIGITAL TELE-CONV has no RAW: choosing FINE+RAW at 35 or 50 mm saves a 28 mm picture
        # (RAW Teleconverter is not on the card). The two pictures differ in framing, so the RAW+JPEG
        # JPEG is checked on its own: one negative, not two.
        guide.report['raw_jpeg'] = dict(quality=label, focal=focal, raw_zoom=raw['zoom'],
                                        jpeg=dict(photo=jpeg['photo'], passes=jpeg['passes'], status=jpeg['status']),
                                        raw=dict(photo=raw['photo'], passes=raw['passes'], status=raw['status'],
                                                 preview_age_ticks=raw['preview_age']))
        guide.report['raw_jpeg'].update(_single_negative(camera, raw['photo']))
        assert jpeg['passes'] == 1 and jpeg['status'] in APPLIED, guide.report['raw_jpeg']
        assert (raw['passes'], raw['status']) == (1, REPEAT), ('one negative per capture', guide.report['raw_jpeg'])
        return
    if blocks:
        difference = np.abs(_blocks(raw['ycc'].astype(float))-_blocks(jpeg['ycc'].astype(float)))
    else:
        difference = np.abs(raw['ycc'][ROWS].astype(int)-jpeg['ycc'][ROWS].astype(int))
    mean = [round(float(difference[..., c].mean()), 3) for c in range(3)]
    p99 = [round(float(np.percentile(difference[..., c], 99)), 3) for c in range(3)]
    guide.report['raw_jpeg'] = dict(quality=label, focal=focal, effects=[e[0] for e in effects], blocks=blocks,
                                    jpeg=dict(photo=jpeg['photo'], passes=jpeg['passes'], status=jpeg['status']),
                                    raw=dict(photo=raw['photo'], passes=raw['passes'], status=raw['status'],
                                             preview_age_ticks=raw['preview_age']),
                                    difference_mean=mean, difference_p99=p99)
    assert jpeg['passes'] == 1 and jpeg['status'] in APPLIED, guide.report['raw_jpeg']
    assert raw['passes'] == 1, ('one negative per RAW+JPEG capture', guide.report['raw_jpeg'])
    assert raw['status'] == REPEAT, ('the JPEG encode leaves the negated plane alone', guide.report['raw_jpeg'])
    assert max(mean) < tolerance[0] and max(p99) < tolerance[1], (
        f'the {label} JPEG is the JPEG-only negative', guide.report['raw_jpeg'])


def _raw_guide(name, title, quality, focal=0, effects=(), blocks=False, start=negative_raw_ready, upscale=True):
    def run(camera, guide):
        _raw_matches_jpeg(camera, guide, quality, focal, effects, blocks, upscale=upscale)
    run.__name__ = name
    run.walkthrough_factory = True
    if focal:       # whether the encoder enlarges a 35 or 50 mm crop to the IMAGE SIZE
        settings = json.dumps({'teleconverter': {'upscale_jpeg': upscale}})+'\n'
        run = card_files({'FUJIMOD/SETTINGS.JSN': settings.encode()})(run)
    return still_capture_inputs(walkthrough(title, start_from=start)(run))


negative_fine_raw = _raw_guide('negative_fine_raw', 'Record the same color negative in FINE+RAW as in FINE', 0)
negative_normal_raw = _raw_guide('negative_normal_raw', 'Record the same color negative in NORMAL+RAW as in FINE', 1)
# DIGITAL FOCAL LENGTH (35 and 50 mm) exists only where the stock menu offers it (teleconverter.offered():
# False on the X30).
if TELECONVERTER:
    negative_fine_raw_35mm = _raw_guide('negative_fine_raw_35mm', 'Record one color negative in FINE+RAW after 35mm', 0, 1)
    negative_fine_raw_50mm = _raw_guide('negative_fine_raw_50mm', 'Record one color negative in FINE+RAW after 50mm', 0, 2)
    negative_fine_raw_native_35mm = _raw_guide(
        'negative_fine_raw_native_35mm', 'Record one color negative in FINE+RAW after 35mm saved at its own size', 0, 1,
        upscale=False)
    negative_fine_raw_native_50mm = _raw_guide(
        'negative_fine_raw_native_50mm', 'Record one color negative in FINE+RAW after 50mm saved at its own size', 0, 2,
        upscale=False)
negative_fine_raw_frame = _raw_guide(
    'negative_fine_raw_frame', 'Record the same framed color negative in FINE+RAW as in FINE', 0,
    effects=(('borders_enabled_item', 1, 'ON'),))


# The whole chain before NEGATIVE. On the camera it ran past the 3 s the preview's record lasted, so the
# JPEG's encode ran the chain a second time and NEGATIVE turned the negative back into a washed-out
# positive. Grain differs per shot: the JPEGs are compared in 16-pixel block means.
CHAIN = (('color_chrome_effect_item', 2, 'STRONG'), ('clarity_item', 4, '+1'),
         ('film_grain_graininess_item', 2, 'STRONG'), ('halation_strength_item', 3, 'STRONG'))


@still_capture_inputs
@needs_built('film-grain')
@walkthrough('Record color negatives with COLOR CHROME, CLARITY, GRAIN EFFECT and HALATION', start_from=negative_raw_ready)
def negative_raw_chain_ready(camera, guide):
    for item, index, value in CHAIN:
        apply_menu_choice(camera, guide, item, index, value)
    camera.return_to_shooting()


negative_fine_raw_chain = needs_built('film-grain')(_raw_guide(
    'negative_fine_raw_chain',
    'Record the same color negative in FINE+RAW as in FINE with COLOR CHROME, CLARITY, GRAIN EFFECT and HALATION', 0,
    blocks=True, start=negative_raw_chain_ready))


# The same at about the camera's rate: six instructions per 12 MHz guest tick (72 M a second; the camera
# ran grain's 34.5 M instructions per core in 0.40-0.45 s). At the
# default rate the chain runs about three times faster than on the camera and the JPEG's encode began
# 2.2 s after the preview's (0.6 s with NEGATIVE alone); at this rate NEGATIVE and CLARITY alone take it
# past the 3 s the preview's record used to last, as on the camera, where the JPEG then ran the chain a
# second time and NEGATIVE turned the negative back into a washed-out positive. Stock menu lists time out
# at this rate and the guide has 60 CPU seconds: the effects come from SETTINGS.JSN, the exposure is
# program AE and there is one shot, checked without a reference.
# The camera rate is measured on the X70 only: its board profile (x70-110-rec) and overlays are the X70's.

CAMERA_RATE_SETTINGS = {'FUJIMOD/SETTINGS.JSN': (json.dumps({
    'film-negative': {'negative': 'on'}, 'clarity': {'value': 5}})+'\n').encode()}
LATE = 300                       # 10 ms ticks: the 3 s the preview's record used to last


if firmware_id() == 'x70-110':
    @board_profile('x70-110-rec', private_overlays=('x70-110-browser-camera-inputs', 'x70-110-q-paint-stress'))
    @card_files(CAMERA_RATE_SETTINGS)
    @walkthrough('Record a color negative in FINE+RAW with CLARITY at the camera\'s speed')
    def negative_fine_raw_camera_rate(camera, guide):
        manual_focus(camera, guide)
        _scene(camera, guide)
        choose_quality(camera, guide, *RAW_QUALITIES[0])
        shot = _shot_ycc(camera, guide, 'raw_jpeg')
        guide.report['camera_rate'] = dict(photo=shot['photo'], passes=shot['passes'], status=shot['status'],
                                           preview_age_ticks=shot['preview_age'])
        assert shot['preview_age'] > LATE, ('the JPEG began as late as on the camera', guide.report['camera_rate'])
        assert shot['passes'] == 1, ('one negative per RAW+JPEG capture', guide.report['camera_rate'])
        assert shot['status'] == REPEAT, ('the JPEG encode leaves the negated plane alone', guide.report['camera_rate'])
        guide.report['camera_rate'].update(_single_negative(camera, shot['photo']))
