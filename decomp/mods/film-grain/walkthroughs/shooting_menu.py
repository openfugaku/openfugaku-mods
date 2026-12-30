"""GRAIN EFFECT > STRENGTH and SIZE, every option applied through native input
and checked on the saved JPEG and in FUJIMOD/SETTINGS.JSN."""
from io import BytesIO
import struct

import numpy as np
from PIL import Image

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.per_theme import for_each_theme
from tools.film_grain.statistics import (
    ENGINE_SIZES, FLOOR_SD, FLOOR_SD_SIGMA, STRENGTHS, assert_grain, jpeg_luma, margin_box, measure as _grain,
    shot_target,
)
from tools.film_grain.host import Engine
from tools.walkthroughs.drive import hold_burst, select_burst_drive
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.photos import keep_photo
from tools.walkthroughs import saved_settings

# struct FM_CoreJob (lib/core1-job): CPU0's last nonce, after live, started, done, canceled, stalled and outstanding.
STORE_JOB_NONCE = 6 * 4

GRAININESS = ('OFF', 'WEAK', 'STRONG')
SIZES = ('SMALL', 'LARGE')
# A flat sky region of the default scene (4896 x 3264).
SKY = (2600, 600, 512, 384)
CONTINUOUS_DRIVE = 1


def _sky_luma(camera, photo):
    x, y, w, h = SKY
    return jpeg_luma(camera.card_file(photo['path']))[y:y + h, x:x + w].astype(float)


def _plane_luma(camera):
    """The last shot's developed Y around SKY, read from the window film-grain
    recorded: the plane the body encoded, which its JPEG has partly lost."""
    left, top, right, bottom = margin_box(SKY)
    window = camera.symbols['film_grain_last_window']
    address, pitch = camera.word(window), camera.word(window + 4)
    rows = b''.join(bytes(camera.board.read_memory(address + row * pitch + left * 2, (right - left) * 2, 0))
                    for row in range(top, bottom))
    packed = np.frombuffer(rows, dtype=np.uint8).reshape(bottom - top, (right - left) // 2, 4)
    return packed[:, :, :2].reshape(bottom - top, right - left), (left, top)


_engine = []


def _target(camera, plane, photo, strength, size=1, apply=None):
    """The body's grain (strength: Q4 luma sd, size: the engine's), from the host build of lib/grain with the
    store, or apply's as shot_target takes it, on the OFF plane's sky, encoded as photo was."""
    with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
        quantization = image.quantization
    if apply is None:
        if not _engine:
            _engine.append(Engine())
        apply = _engine[0].apply
    return shot_target(strength, size, *plane, quantization, SKY, apply)


def _grain_tags(camera, photo):
    """The photo's MakerNote grain tags: GrainEffectRoughness, GrainEffectSize and FujiMod's setting (0x1f01)."""
    with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
        maker = image.getexif().get_ifd(0x8769).get(0x927c, b'')
    assert maker[:8] == b'FUJIFILM', 'Captured file lacks native Fuji MakerNote'
    offset = struct.unpack_from('<I', maker, 8)[0]
    count = struct.unpack_from('<H', maker, offset)[0]
    tags = [struct.unpack_from('<HHII', maker, offset + 2 + index * 12) for index in range(count)]
    assert [tag for tag, *_ in tags] == sorted(tag for tag, *_ in tags), 'MakerNote tags out of order'
    found = {tag: (kind, length, value & (0xffff if kind == 3 else 0xffffffff)) for tag, kind, length, value in tags}
    return found.get(0x1047), found.get(0x104c), found.get(0x1f01)


def _high_pass_sd(luma):
    from scipy.ndimage import uniform_filter
    return float((luma - uniform_filter(luma, 5)).std())


# grain.schema.json defaults; the settings writer omits values equal to them.
SAVED_DEFAULTS = {'roughness': 'off', 'size': 'small'}


def _view_effect(camera, guide, shown):
    """The GRAIN EFFECT row on its SHOOTING MENU page, reading OFF or ON."""
    with guide.step(f'View GRAIN EFFECT {shown}'):
        camera.select_menu_item(ref(menu='film_grain_effect_item'))
        # A declared row is published by its record's key.
        record = camera.inventory.items[camera.symbols['film_grain_effect_item']]
        assert camera.menu()['selected_item']['value'] == record['key']


def _saved(camera, key):
    section = saved_settings.section(camera, 'grain', {})
    if section is None:
        return None
    return section.get(key, SAVED_DEFAULTS[key])


def _no_store_faults(camera):
    """The plan places the grain store and the build checks it, so an unplaced store or a stopped store job is a
    fault, never a path the shots rely on (lib/grain store.c, x70_grain_store_faults)."""
    if 'x70_grain_store_faults' in camera.symbols:
        assert camera.word(camera.symbols['x70_grain_store_faults']) == 0, 'grain store fault'


@still_capture_inputs
@walkthrough('Choose the grain strength')
def grain_graininess(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    verify_grain_strengths(camera, guide, *grain_off_reference(camera, guide))


def grain_off_reference(camera, guide):
    camera.return_to_shooting()
    reference = camera.take_photo()
    plane = _plane_luma(camera)
    with guide.step('View a photograph with the default grain OFF'):
        stock = _sky_luma(camera, reference)
    return plane, stock


def verify_grain_strengths(camera, guide, plane, stock):
    measured, targets = {}, {}
    # A choice commits only when it changes the value: leave OFF first.
    for index in (1, 0, 2):
        label = GRAININESS[index]
        apply_menu_choice(camera, guide, 'film_grain_graininess_item', index, label)

        def verify(camera, guide, index=index, label=label):
            _view_effect(camera, guide, 'ON' if index else 'OFF')
            camera.return_to_shooting()
            photo = camera.take_photo()
            keep_photo(camera, photo, label)
            camera.enter_playback(photo)
            with guide.step(f'View the photograph with STRENGTH {label}'):
                # X100VI codes: roughness 0/32/64, size 0 OFF or 16 SMALL; the setting is GRAININESS | SIZE << 4.
                assert _grain_tags(camera, photo) == ((4, 1, 32 * index), (3, 1, 16 if index else 0), (3, 1, index))
                measured[label] = _grain(_sky_luma(camera, photo), stock)
                if index:
                    targets[label] = _target(camera, plane, photo, STRENGTHS[label]['SMALL'])
                else:
                    # Within the noise floor: its mean plus three sigmas.
                    assert measured[label]['sd'] < FLOOR_SD + 3 * FLOOR_SD_SIGMA, measured
            camera.half_press_shutter()
            camera.return_to_shooting()
            camera.wait_until(lambda: _saved(camera, 'roughness') == label.lower(),
                              f'STRENGTH {label} saved', seconds=10)
        camera.verify_option('film_grain_graininess_item', index, verify)
    guide.report['grain_sky'] = measured
    guide.report['grain_sky_targets'] = targets
    # Compare each strength with the reference on this run's OFF shot, which
    # already carries the grain shot's JPEG requantization. The OFF-to-OFF
    # difference is one later shot's drift from the reference, not a per-shot
    # noise the grain shot also carries: its covariance does not belong in
    # the shot's statistics, so assert_grain adds the camera's FLOOR_SD
    # allowance for a shot retaining the noise floor instead.
    grain = {label: assert_grain(measured[label], label, 'SMALL', target=targets[label])
             for label in GRAININESS[1:]}
    guide.report['grain_sky_checked'] = grain
    assert measured['WEAK']['sd'] > measured['OFF']['sd'] + .15, measured
    # The X100VI's levels are WEAK 8 and STRONG 16. The JPEG takes some of
    # the ratio of 2: the targets' ratio is 1.86 on the X70 and 1.46 on the
    # X-E2S, whose STRONG shot overflows and retries at coarser quantization.
    assert grain['STRONG']['sd'] > 1.25 * grain['WEAK']['sd'], grain


@still_capture_inputs
@walkthrough('Choose the grain size', role='hero', hero=ref(menu='film_grain_size_item'))
def grain_size(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    camera.return_to_shooting()
    reference = camera.take_photo()
    plane = _plane_luma(camera)
    with guide.step('View a photograph with the default grain OFF'):
        stock = _sky_luma(camera, reference)
    keep_photo(camera, reference, 'OFF')
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 2, 'STRONG')
    measured, targets = {}, {}
    # A choice commits only when it changes the value: leave SMALL first.
    for index in (1, 0):
        label = SIZES[index]
        apply_menu_choice(camera, guide, 'film_grain_size_item', index, label)

        def verify(camera, guide, index=index, label=label):
            _view_effect(camera, guide, 'ON')
            camera.return_to_shooting()
            photo = camera.take_photo()
            keep_photo(camera, photo, f'STRONG · {label}')
            camera.enter_playback(photo)
            with guide.step(f'View the photograph with size {label}'):
                measured[label] = _grain(_sky_luma(camera, photo), stock)
                targets[label] = _target(camera, plane, photo, STRENGTHS['STRONG'][label], ENGINE_SIZES[label])
            camera.half_press_shutter()
            camera.return_to_shooting()
            camera.wait_until(lambda: _saved(camera, 'size') == label.lower(),
                              f'SIZE {label} saved', seconds=10)
        camera.verify_option('film_grain_size_item', index, verify)
    guide.report['grain_sky'] = measured
    guide.report['grain_sky_targets'] = targets
    # SIZE changes lag 1 and lag 3: SMALL is independent per pixel, LARGE the
    # X100VI's five-tap low-pass.
    # The emulator renders an unchanged scene identically (grain_graininess
    # measures its OFF floor as sd 0), so there is no floor to remove.
    no_floor = dict(sd=0., h1=0., h3=0., v1=0., v3=0.)
    for label, stats in measured.items():
        assert_grain(stats, 'STRONG', label, floor=no_floor, target=targets[label])
    # LARGE has half of SMALL's strength (film-grain grain.c); the JPEG moves
    # the saved ratio, so compare it with the targets'.
    ratio, target_ratio = (measured['LARGE']['sd'] / measured['SMALL']['sd'],
                           targets['LARGE']['sd'] / targets['SMALL']['sd'])
    assert abs(ratio - target_ratio) < .15, (ratio, target_ratio, measured)
    # Reference lag-one differences are about 0.7 on both axes.
    for key in ('h1', 'v1'):
        assert measured['LARGE'][key] > measured['SMALL'][key] + .3, (key, measured)
    _no_store_faults(camera)


@still_capture_inputs
@walkthrough('Shoot bursts with grain')
def continuous_drive(camera, guide):
    """Burst frames get grain as single frames do."""
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 2, 'STRONG')
    camera.return_to_shooting()
    single = _high_pass_sd(_sky_luma(camera, camera.take_photo()))
    select_burst_drive(camera, guide)
    assert input_setting(camera, 'cont_mode') == CONTINUOUS_DRIVE
    # No store renewal competes with a burst's frames: core 1 gets no store job until the burst is over
    # (lib/grain store.c, "Renewal"). The core-1 state's nonce counts store jobs submitted.
    store_jobs = camera.word(camera.symbols['x70_grain_store_core1'] + STORE_JOB_NONCE)
    paths = hold_burst(camera, guide, 3)
    assert camera.word(camera.symbols['x70_grain_store_core1'] + STORE_JOB_NONCE) == store_jobs, 'renewed in a burst'
    with guide.step('View the burst photographs'):
        for path in paths:
            assert abs(_high_pass_sd(_sky_luma(camera, dict(path=path))) - single) < 0.3, (single, path)
    _no_store_faults(camera)


for_each_theme(grain_graininess)
for_each_theme(grain_size)
