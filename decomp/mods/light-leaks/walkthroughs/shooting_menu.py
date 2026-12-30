"""FILM EFFECTS > LIGHT LEAKS > LEAKS, COLOR and EXPIRED, every option applied through native
input and checked on the saved JPEG of a flat scene and in
FUJIMOD/SETTINGS.JSN. Every shot draws its own random leak, and some frames
have none, so a check shoots (at most SHOTS times) until the pass reports a
leak (light_leaks_last_blobs)."""
from io import BytesIO

import numpy as np
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.developed_effects import settle_exposure
from tools.walkthroughs.drive import hold_burst, select_burst_drive
from tools.walkthroughs.fixtures import ordinary_still_inputs, still_capture_inputs
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.menu_labels import select_reference
from tools.walkthroughs.photos import keep_photo, latest_saved_photo
from tools.walkthroughs import saved_settings
from tools.walkthroughs.films.catalog import fresh_photo_dimensions
from tools.walkthroughs.target import firmware_id

LEVELS = ('OFF', 'SUBTLE', 'STRONG')
COLORS = ('WARM', 'RED', 'RAINBOW')
EXPIRED = ('OFF', 'ON')
WIDTH, HEIGHT = fresh_photo_dimensions(firmware_id())
SCENE = (WIDTH//2, HEIGHT//2)
SHOTS = 8
BLOCK = 24
DEFAULTS = {'leaks': 'off', 'color': 'warm', 'expired': 'off'}
LEAK_BLOCK_GAIN = 8.0            # luma over the OFF shot in the brightest block (the leak)
EXPIRED_BLACK_LIFT = 3.0
LIGHT_LEAKS = 'light_leaks_item'  # the row's record on the FILM EFFECTS page


def _scene(camera, guide):
    """A dark field (left) and a mid-gray field (right): exposure stays near normal."""
    rgb = np.full((HEIGHT, WIDTH, 3), 12, np.uint8)
    rgb[:, SCENE[0]:] = 110
    with guide.fixture('A dark field beside a gray field'):
        camera.set_scene_rgb(WIDTH, HEIGHT, rgb.tobytes())


def _planes(camera, photo):
    """Y, Cb, Cr at 1/8 size, from the stored planes (no RGB round trip)."""
    payload = photo.get('_payload') or camera.card_file(photo['path'])
    with Image.open(BytesIO(payload)) as image:
        assert image.size == (WIDTH, HEIGHT), image.size
        image.draft('YCbCr', (WIDTH//8, HEIGHT//8))
        assert image.mode == 'YCbCr', image.mode
        return np.asarray(image, dtype=float)


def _blocks(plane):
    h, w = plane.shape[0]//BLOCK*BLOCK, plane.shape[1]//BLOCK*BLOCK
    return plane[:h, :w].reshape(h//BLOCK, BLOCK, w//BLOCK, BLOCK).mean(axis=(1, 3))


def _word(camera, name):
    return camera.word(camera.symbols['light_leaks_' + name])


def _saved(camera, key):
    section = saved_settings.section(camera, 'light-leaks', {})
    if section is None:
        return None
    return section.get(key, DEFAULTS[key])


def _shooting(camera):
    camera.half_press_shutter()
    camera.return_to_shooting()


def _reference(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    _scene(camera, guide)
    camera.return_to_shooting()
    settle_exposure(camera)
    photo = camera.take_photo()
    with guide.step('View a photograph with LIGHT LEAKS OFF'):
        return _planes(camera, photo)


@ordinary_still_inputs
@walkthrough('Prepare the light leaks scene and OFF reference', role='test')
def light_leaks_reference(camera, guide):
    _reference(camera, guide)
    camera.return_to_shooting()


def _leak_photo(camera, guide, reference, caption):
    """Shoot until a frame has a visible leak: the planes, the shots it took,
    the seeds seen. Each seed comes from the 10 ms tick, so which frames get a
    leak, and how large it is, depends on the guide's timing: a frame without
    a leak, or with one too small or faint for the block check (a SUBTLE edge
    glow), is followed by another shot."""
    settle_exposure(camera)
    seeds = []
    without = 0 if _word(camera, 'expired') else 2     # EXPIRED still applies its look
    for attempt in range(1, SHOTS + 1):
        shots = _word(camera, 'shots')
        photo = camera.take_photo()
        assert _word(camera, 'shots') == shots + 1, 'one pass per shot'
        seeds.append(_word(camera, 'last_seed'))
        if _word(camera, 'last_blobs'):
            assert _word(camera, 'last_status') == 0 and _word(camera, 'last_tiles') > 0
            planes = _planes(camera, photo)
            if _added(planes, reference)['peak'] > LEAK_BLOCK_GAIN:
                keep_photo(camera, photo, caption)
                camera.enter_playback(photo)
                with guide.step('View the photograph with a light leak'):
                    return planes, attempt, seeds
            continue
        assert _word(camera, 'last_status') == without, ('a frame without a leak', _word(camera, 'last_status'))
    raise AssertionError(('no visible leak in %d shots' % SHOTS, seeds))


def _toned(planes, reference):
    """The reference with its luma mapped, level by level, to the median luma
    the other shot has at that level. The emulator exposes shots of the
    unchanged scene a step apart depending on when they are taken (the
    right-hand corners of the gray field then differ by up to about 6 levels).
    A per-level map removes that step but not a local leak, which covers only
    part of the pixels at any level."""
    levels = np.clip(np.rint(reference[..., 0]), 0, 255).astype(int)
    table = np.arange(256, dtype=float)
    for level in np.unique(levels):
        table[level] = np.median(planes[..., 0][levels == level])
    toned = reference.copy()
    toned[..., 0] = table[levels]
    return toned


def _added(planes, reference):
    d = planes - reference
    luma = _blocks(d[..., 0])
    lit = luma > LEAK_BLOCK_GAIN / 2
    red = (_blocks(d[..., 2]) - _blocks(d[..., 1]))[lit]
    return dict(peak=float(luma.max()), lit_blocks=int(lit.sum()), red=float(red.mean()) if red.size else 0.0)


def _check_row(camera, guide, shown):
    with guide.step(f'View LIGHT LEAKS {shown}'):
        select_reference(camera, ref(menu=LIGHT_LEAKS))
        camera.press('down', navigation=True)
        camera.press('up', navigation=True)
        # A declared row is published by its record's key.
        record = camera.inventory.items[camera.symbols[LIGHT_LEAKS]]
        assert camera.menu()['selected_item']['value'] == record['key']


@walkthrough('Choose the light leaks level')
def light_leaks_level(camera, guide):
    # A choice commits only when it changes the value: leave OFF first.
    _levels(camera, guide, (1, 0), 'light_leaks_level')


@walkthrough('Choose the STRONG light leaks level')
def light_leaks_level_strong(camera, guide):
    _levels(camera, guide, (2,), 'light_leaks_level_strong')


def _levels(camera, guide, indices, key, *, verify_off_photo=True, resumed=False):
    # A hero that resumes the reference guide reads the photograph it left
    # instead of setting the scene and shooting it again.
    if resumed:
        photo = latest_saved_photo(camera, strict=True)
        if not verify_off_photo:
            keep_photo(camera, photo, 'OFF')
        reference = _planes(camera, photo)
    else:
        reference = _reference(camera, guide)
    results = {}
    for index in indices:
        label = LEVELS[index]
        apply_menu_choice(camera, guide, 'light_leaks_level_item', index, label)

        def verify(camera, guide, index=index, label=label):
            _check_row(camera, guide, label)
            camera.return_to_shooting()
            if index:
                planes, attempts, seeds = _leak_photo(camera, guide, reference, label)
                results[label] = _added(planes, reference)
                results[label].update(attempts=attempts, seeds=seeds)
                assert results[label]['peak'] > LEAK_BLOCK_GAIN, ('a leak is applied', label, results)
                assert results[label]['red'] > 0, ('WARM light is red', label, results)
            elif verify_off_photo:
                settle_exposure(camera)
                shots = _word(camera, 'shots')
                photo = camera.take_photo()
                keep_photo(camera, photo, label)
                camera.enter_playback(photo)
                with guide.step('View the photograph with LEAKS OFF'):
                    assert _word(camera, 'shots') == shots, 'OFF never runs the pass'
                    planes = _planes(camera, photo)
                    off = _added(planes, _toned(planes, reference))
                    assert off['peak'] < LEAK_BLOCK_GAIN / 2, ('no leak with OFF', off)
            else:
                assert _word(camera, 'level') == index, 'OFF is applied at runtime'
            _shooting(camera)
            camera.wait_until(lambda: _saved(camera, 'leaks') == label.lower(),
                              f'LEAKS {label} saved', seconds=10)
        camera.verify_option('light_leaks_level_item', index, verify)
    guide.report[key] = results


@walkthrough('Choose the light leaks color', start_from=light_leaks_reference,
             role='hero', hero=ref(menu='light_leaks_color_item'))
def light_leaks_color(camera, guide):
    assert _word(camera, 'level') == 0, 'the color hero starts with LEAKS OFF'
    photo = latest_saved_photo(camera, strict=True)
    keep_photo(camera, photo, 'OFF')
    reference = _planes(camera, photo)
    apply_menu_choice(camera, guide, 'light_leaks_level_item', 2, 'STRONG')
    results = {}
    # Leave WARM first, then reselect it.
    for index in (1, 2, 0):
        label = COLORS[index]
        apply_menu_choice(camera, guide, 'light_leaks_color_item', index, label)

        def verify(camera, guide, index=index, label=label):
            _check_row(camera, guide, 'STRONG')
            camera.return_to_shooting()
            assert _word(camera, 'color') == index, (label, index)
            if label == 'RED':
                planes, attempts, seeds = _leak_photo(camera, guide, reference, f'STRONG · {label}')
                results[label] = _added(planes, reference)
                results[label].update(attempts=attempts, seeds=seeds)
                assert results[label]['peak'] > LEAK_BLOCK_GAIN, (label, results)
                assert results[label]['red'] > 0, (label, 'RED leaks are red', results)
            else:
                results[label] = dict(color=index)
            _shooting(camera)
            camera.wait_until(lambda: _saved(camera, 'color') == label.lower(),
                              f'COLOR {label} saved', seconds=10)
        camera.verify_option('light_leaks_color_item', index, verify)
    guide.report['light_leaks_color'] = results


@ordinary_still_inputs
@walkthrough('Choose expired film', role='hero', hero=ref(menu='light_leaks_expired_item'))
def light_leaks_expired(camera, guide):
    reference = _reference(camera, guide)
    results = {}
    for index in (1, 0):
        label = EXPIRED[index]
        apply_menu_choice(camera, guide, 'light_leaks_expired_item', index, label)

        def verify(camera, guide, index=index, label=label):
            _check_row(camera, guide, 'EXPIRED' if index else 'OFF')
            camera.return_to_shooting()
            settle_exposure(camera)
            shots = _word(camera, 'shots')
            photo = camera.take_photo()
            keep_photo(camera, photo, f'EXPIRED {label}')
            camera.enter_playback(photo)
            with guide.step(f'View the photograph with EXPIRED {label}'):
                planes = _planes(camera, photo)
                dark = planes[:, :SCENE[0]//8 - 8]
                gray = reference[:, :SCENE[0]//8 - 8]
                lift = float(dark[..., 0].mean() - gray[..., 0].mean())
                results[label] = dict(black_lift=round(lift, 3),
                                      saturation=round(float(np.abs(planes[..., 1:] - 128).mean()), 3))
                if index:
                    assert _word(camera, 'shots') == shots + 1 and _word(camera, 'last_status') == 0
                    assert _word(camera, 'last_blobs') == 0, 'EXPIRED alone adds no leak'
                    assert lift > EXPIRED_BLACK_LIFT, ('the blacks are lifted', results)
                else:
                    assert _word(camera, 'shots') == shots, 'OFF never runs the pass'
                    assert abs(lift) < EXPIRED_BLACK_LIFT, ('the dark field is as shot', results)
            _shooting(camera)
            camera.wait_until(lambda: _saved(camera, 'expired') == label.lower(),
                              f'EXPIRED {label} saved', seconds=10)
        camera.verify_option('light_leaks_expired_item', index, verify)
    guide.report['light_leaks_expired'] = results


@walkthrough('Shoot LIGHT LEAKS with EXPIRED')
def leaks_and_expired(camera, guide):
    reference = _reference(camera, guide)
    apply_menu_choice(camera, guide, 'light_leaks_level_item', 2, 'STRONG')
    apply_menu_choice(camera, guide, 'light_leaks_expired_item', 1, 'ON')
    camera.return_to_shooting()
    planes, attempts, seeds = _leak_photo(camera, guide, reference, 'STRONG · EXPIRED ON')
    added = _added(planes, reference)
    guide.report['leaks_and_expired'] = dict(added, attempts=attempts, seeds=seeds)
    assert added['peak'] > LEAK_BLOCK_GAIN, added
    assert len(set(seeds)) == len(seeds), 'each shot draws its own seed'


@still_capture_inputs
@walkthrough('Shoot bursts with EXPIRED')
def continuous_drive(camera, guide):
    """Burst frames run the pass as single frames do, each with its own seed: EXPIRED draws its lift, cast and
    saturation per shot (lib/light-leaks), so a burst frame is checked as a single EXPIRED shot is, against the OFF
    reference, not byte for byte."""
    reference = _reference(camera, guide)
    apply_menu_choice(camera, guide, 'light_leaks_expired_item', 1, 'ON')
    camera.return_to_shooting()
    select_burst_drive(camera, guide)
    assert input_setting(camera, 'cont_mode') == 1
    shots = _word(camera, 'shots')
    paths = hold_burst(camera, guide, 3)
    with guide.step('View the burst photographs'):
        assert _word(camera, 'shots') == shots + len(paths) and _word(camera, 'last_status') == 0
        black = float(reference[:, :SCENE[0]//8 - 8, 0].mean())
        lifts = [float(_planes(camera, dict(path=path))[:, :SCENE[0]//8 - 8, 0].mean()) - black for path in paths]
        guide.report['burst_black_lift'] = [round(lift, 3) for lift in lifts]
        assert min(lifts) > EXPIRED_BLACK_LIFT, ('the blacks are lifted', lifts)
