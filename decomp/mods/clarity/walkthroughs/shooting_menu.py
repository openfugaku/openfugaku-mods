"""CLARITY: every value from -5 to +5 applied through native input and
checked on the saved JPEG of a checkerboard scene against the reference
implementation, in FUJIMOD/SETTINGS.JSN, and in continuous drive."""

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.input_settings import input_setting
from tools.walkthroughs.developed_effects import settle_exposure
from tools.walkthroughs.drive import hold_burst, select_burst_drive
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.photos import keep_photo
from tools import still_timing_record

from . import _scene as scene
from tools.walkthroughs import saved_settings

# clarity.c clarity_choices, top to bottom.
VALUES = tuple(range(5, -6, -1))
APPLIED = (0, 3)                  # with core 1, or on CPU0 alone
CONTINUOUS_DRIVE = 1
LOCAL_CONTRAST = 220             # FM_LOOK_LOCAL_CONTRAST
SIZE = (scene.WIDTH, scene.HEIGHT)
# JPEG rounding and shot-to-shot exposure, in levels of the square contrast.
TOLERANCE = 2.0


def _saved(camera):
    """The saved value, 0 when omitted."""
    section = saved_settings.section(camera, 'clarity', {})
    if section is None:
        return None
    return section.get('value', 0)


def _word(camera, name):
    return camera.word(camera.symbols[name])


def _signed(camera, name):
    value = _word(camera, name)
    return value - (1 << 32) if value >> 31 else value


def _pass_us(camera):
    """The last JPEG run's CLARITY pass in microseconds of the kernel timer (lib/still-passes'
    x70_still_timing: 3 MHz counts per pass, by order)."""
    counts = still_timing_record.read(camera)['passes']
    return round(counts[LOCAL_CONTRAST] / 3) if LOCAL_CONTRAST in counts else None


def _view_row(camera, guide, label):
    # The choice leaves the Focalized menu on the row it applied; a stock-style
    # menu closes, so this opens it again. The row is asserted inside the
    # option's own step, without a second step's frame for every value.
    camera.select_menu_item(ref(menu='clarity_item'))
    selected = camera.menu()['selected_item']
    # Focalized rows name their record; a stock list's rows carry only the key.
    assert selected.get('menu_item', camera.symbols['clarity_item']) == camera.symbols['clarity_item'], selected
    row = camera.inventory.items[camera.symbols['clarity_item']]
    assert selected['value'] == row['key']


def _label(value):
    return f'{value:+d}' if value else '0'


def _check_shot(camera, guide, label, value, off_y, base, results, size=SIZE):
    """Shoot and compare the squares' contrast with the reference
    implementation's prediction (0: unchanged, no pass)."""
    count = _word(camera, 'clarity_shots')
    _view_row(camera, guide, label)
    camera.return_to_shooting()
    photo = camera.take_photo()
    keep_photo(camera, photo, label)
    camera.enter_playback(photo)
    with guide.step(f'View the photograph with CLARITY {label}'):
        observed = scene.contrast(scene.luma(camera, photo, size), size)
        if value:
            expected = scene.predicted(off_y, value, size)
            assert _word(camera, 'clarity_shots') == count + 1, 'one pass per shot'
            assert _word(camera, 'clarity_last_status') in APPLIED, _word(camera, 'clarity_last_status')
            assert _signed(camera, 'clarity_last_value') == value
            assert abs(observed - expected) <= TOLERANCE, (label, observed, expected)
        else:
            expected = base
            assert _word(camera, 'clarity_shots') == count, '0 never runs the pass'
            assert abs(observed - base) <= TOLERANCE, (observed, base)
        results[label] = dict(observed=round(observed, 3), predicted=round(expected, 3))
        if value:
            results[label].update(status=_word(camera, 'clarity_last_status'),
                                  core1_bands=_word(camera, 'clarity_last_core1_bands'), us=_pass_us(camera))
    camera.half_press_shutter()
    camera.return_to_shooting()


def _prepare(camera, guide, size=SIZE):
    """MF, the checkerboard and an OFF reference photograph."""
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    scene.draw(camera, guide)
    camera.return_to_shooting()
    # The first shot after the scene changes is exposed before AE settles: let
    # live view level it off instead of spending a capture on it.
    settle_exposure(camera)
    assert _signed(camera, 'clarity_value') == 0, '0 by default'
    with guide.step('View a photograph with CLARITY 0'):
        photo = camera.take_photo()
        keep_photo(camera, photo, '0')
        off_y = scene.luma(camera, photo, size)
    base = scene.contrast(off_y, size)
    return off_y, base, {'0': dict(observed=round(base, 3), predicted=round(base, 3))}


def _choose(camera, guide, value, off_y, base, results, size=SIZE, row_step=True, photograph=True,
            choice_step=True):
    index = VALUES.index(value)
    label = _label(value)
    apply_menu_choice(camera, guide, 'clarity_item', index, label, row_step=row_step,
                      choice_step=choice_step)

    def verify(camera, guide):
        if photograph:
            _check_shot(camera, guide, label, value, off_y, base, results, size)
            camera.wait_until(lambda: _saved(camera) == value, f'CLARITY {label} saved', seconds=10)
        else:
            # The applied choice leaves the menu on its row, where the next
            # choice starts. The per-value guides shoot each of these values,
            # compare its JPEG and wait for it in SETTINGS.JSN.
            with guide.step(f'Keep CLARITY {label}'):
                results[label] = dict(value=_signed(camera, 'clarity_value'))
                assert results[label]['value'] == value, results[label]
    camera.verify_option('clarity_item', index, verify)


def _monotonic(values, results, base):
    ordered = [results[_label(value)]['observed'] for value in values]
    assert all(b >= a - 0.5 for a, b in zip(ordered, ordered[1:])), ('CLARITY is monotonic', ordered)


# One guide is capped at 60 CPU-s, so the values are split in four.
@still_capture_inputs
@walkthrough('Choose the weakest positive CLARITY values')
def clarity(camera, guide):
    off_y, base, results = _prepare(camera, guide)
    for value in range(1, 4):
        _choose(camera, guide, value, off_y, base, results)
    guide.report['contrast'] = results
    _monotonic(range(1, 4), results, base)
    assert results['+3']['observed'] > base, results


@still_capture_inputs
@walkthrough('Choose the strongest positive CLARITY values')
def clarity_strong(camera, guide):
    off_y, base, results = _prepare(camera, guide)
    for value in (4, 5):
        _choose(camera, guide, value, off_y, base, results)
    guide.report['contrast'] = results
    _monotonic((4, 5), results, base)
    assert results['+5']['observed'] > base + 3, results


@still_capture_inputs
@walkthrough('Choose the strongest negative CLARITY values')
def clarity_negative(camera, guide):
    off_y, base, results = _prepare(camera, guide)
    for value in range(-5, -2):
        _choose(camera, guide, value, off_y, base, results)
    guide.report['contrast'] = results
    _monotonic(range(-5, -2), results, base)
    assert results['-5']['observed'] < base - 3, results


@still_capture_inputs
@walkthrough('Choose the weakest negative CLARITY values, then 0')
def clarity_negative_zero(camera, guide):
    off_y, base, results = _prepare(camera, guide)
    for value in (-2, -1, 0):
        _choose(camera, guide, value, off_y, base, results)

    guide.report['contrast'] = results
    _monotonic(range(-2, 0), results, base)


@still_capture_inputs
@walkthrough('Shoot bursts with Clarity')
def continuous_drive(camera, guide):
    """Burst frames get CLARITY as single frames do."""
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    scene.draw(camera, guide)
    apply_menu_choice(camera, guide, 'clarity_item', VALUES.index(5), '+5')
    camera.return_to_shooting()
    camera.take_photo()
    single = scene.contrast(scene.luma(camera, camera.take_photo(), SIZE), SIZE)
    select_burst_drive(camera, guide)
    assert input_setting(camera, 'cont_mode') == CONTINUOUS_DRIVE
    paths = hold_burst(camera, guide, 3)
    with guide.step('View the burst photographs'):
        assert _word(camera, 'clarity_last_status') in (0, 3)
        for path in paths:
            burst = scene.contrast(scene.luma(camera, dict(path=path), SIZE), SIZE)
            assert abs(single - burst) < 1.0, (single, burst, path)
