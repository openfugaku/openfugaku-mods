"""X-S10 3.11: AF MISS chooses where the lens goes when single autofocus finds nothing to focus on.

The fitted lens (the X-S10 adapter's stock lens, `fitted_lens`) looks at the stock-lens picture. The guide moves the
lens position at which that picture is sharp. A position outside the lens's travel is a scene out of reach: the contrast
search finds no peak. Each press holds the shutter button half down for the AF timeout.

- STOCK, a scene the search has a peak for: AF MISS has no part in it, whether stock calls the press focused or leaves
  the lens at its best guess.
- STOCK, a scene out of reach: stock drives the lens to its default position, infinity on this lens.
- The row is on the I.Q. page beside MF SNAP FOCUS, and BEFORE PRESS reaches FUJIMOD/SETTINGS.JSN section "af_miss".
- BEFORE PRESS, a scene the search has a peak for: as with STOCK.
- BEFORE PRESS, a scene out of reach: the lens ends where it was before the press.
- The choice is kept over power off.

The guide shows where the stock AF code sends the emulated lens. It does not show how a real lens or a real scene
behaves.
"""
from functools import cache
import json
from pathlib import Path

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.applicability import needs_built

from emulator.viewer.xe4_201.walkthrough import fitted_lens
from emulator.viewer.xs10_311 import focal_nav as nav

ROOT = Path(__file__).resolve().parents[5]
IMAGE_QUALITY, ROW, NEIGHBOR = 'IMAGE QUALITY SETTING', 'AF MISS', 'MF SNAP FOCUS'
STOCK, BEFORE_PRESS = 'STOCK', 'BEFORE PRESS'
CHOICES = {STOCK: 0, BEFORE_PRESS: 1}   # caption: FM_AfMiss_position, in the row's order (af_miss.c)
VALUE = 'FM_AfMiss_position'
# Lens positions; the lens travels 0..4000. A scene in reach lies far from where the lens stands before the press: stock's
# search misses a peak within about 100 units of its start (measured in the emulator).
IN_REACH, OTHER_REACH, OUT_OF_REACH = '3000', '2500', '9000'
NEAR_SUBJECT = 100      # emulator/viewer/xs10_311/af_subject.json: how close stock's AF leaves the lens to its subject
FOCUSED = 2             # stock's AF result byte
SAVE_WAIT = 4_000_000_000


@cache
def _symbols():
    return json.loads((ROOT / 'decomp/mods/targets/xs10-311.json').read_text())['symbols']


def _s16(camera, name):
    return int.from_bytes(camera.read(int(_symbols()[name], 0), 2), 'little', signed=True)


def _counts(camera):
    """Misses the hook reported, and lens positions the mod replaced."""
    return camera.mod_value('FM_AfMiss_reported'), camera.mod_value('FM_AfMiss_replaced')


def _press(camera, guide, title, subject):
    """One half press with the picture sharp at `subject`: the lens position before it and at the release."""
    camera._move_subject(subject)
    start = _s16(camera, 'lens_focus_position')
    with guide.step(title):
        _, final, _ = camera._lens_trace('afs')
    result = camera.read(camera._observation['focus_result']['address'], 1)[0]
    print('AF MISS press', title, 'start', start, 'end', final['focus_at_release'], 'result', result,
          'default', _s16(camera, 'af_contrast_default_position'), 'counts', _counts(camera), flush=True)
    return start, final['focus_at_release'], result


def _peak(camera, guide, title, subject):
    """A press the search has a peak for: the lens ends near the subject and the mod has no part in it."""
    before = _counts(camera)
    _, end, result = _press(camera, guide, title, subject)
    assert abs(end - int(subject)) <= NEAR_SUBJECT, (title, end)
    assert _counts(camera) == before, (title, _counts(camera), before)
    return result


def _saved(camera):
    """af_miss.value in SETTINGS.JSN, in the row's order. None before the first save."""
    from fujimod._native.emulator import NativeError
    try:
        section = saved_settings.section(camera, 'af_miss', {})
    except NativeError as error:
        if str(error) == 'Card path not found':
            return None
        raise
    return None if section is None else section.get('value')


def _open(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, IMAGE_QUALITY))


@needs_built('focalized-ui')
@fitted_lens
@walkthrough('Choose where the lens goes after a missed focus on the X-S10', role='test')
def missed_focus(camera, guide):
    assert camera.mod_value(VALUE) == CHOICES[STOCK] and _counts(camera) == (0, 0)
    _peak(camera, guide, 'STOCK: half-press on a scene in reach', IN_REACH)
    start, end, result = _press(camera, guide, 'STOCK: half-press on a scene out of reach', OUT_OF_REACH)
    default = _s16(camera, 'af_contrast_default_position')
    assert result != FOCUSED and end == default and abs(start - default) > NEAR_SUBJECT, (start, end, default)
    assert _counts(camera) == (1, 0), _counts(camera)

    _open(camera)
    nav.goto_row(camera, NEIGHBOR)
    neighbor = nav.state(camera).row
    nav.goto_row(camera, ROW)
    assert nav.state(camera).row == neighbor + 1, (neighbor, nav.state(camera).row)
    labels = nav.walk_picker(camera, guide, ROW, lambda: camera.mod_value(VALUE), CHOICES)
    assert labels == list(CHOICES), labels
    nav.open_picker(camera, ROW)
    with guide.step(f'Choose {IMAGE_QUALITY} > {ROW} > {BEFORE_PRESS}'):
        nav.apply_choice(camera, CHOICES[BEFORE_PRESS])
    nav.wait_row_shows(camera, ROW, BEFORE_PRESS)
    nav.close_page(camera)
    with guide.step(f'{saved_settings.SETTINGS} af_miss.value is BEFORE PRESS'):
        camera.wait_until(lambda: _saved(camera) == CHOICES[BEFORE_PRESS], 'the choice to be saved',
                          instruction_limit=SAVE_WAIT)

    _peak(camera, guide, 'BEFORE PRESS: half-press on a scene in reach', OTHER_REACH)
    start, end, result = _press(camera, guide, 'BEFORE PRESS: half-press on a scene out of reach', OUT_OF_REACH)
    assert abs(start - default) > NEAR_SUBJECT, (start, default)
    assert result != FOCUSED and end == start, (start, end, result)
    assert _counts(camera) == (2, 1), _counts(camera)
    assert camera.focal_health().error == 0

    with guide.step('Switch the camera off and start it again'):
        camera.restart_with_sd_card()
    with guide.step('AF MISS is still BEFORE PRESS'):
        camera.wait_until(lambda: camera.mod_value(VALUE) == CHOICES[BEFORE_PRESS], 'the saved choice', seconds=30)
        assert _saved(camera) == CHOICES[BEFORE_PRESS], _saved(camera)
