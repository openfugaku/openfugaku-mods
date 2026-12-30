"""X-T3 5.11: IMAGE QUALITY SETTING > HIGHLIGHT TONE and SHADOW TONE in the Focal menu, the stock +4..-2 values and the
mod's half steps +3.5, +2.5, +1.5, +0.5, -0.5 and -1.5 (keys 10..15). Either row opens the screen that steps
both; in a build with tone-curve the one row TONE CURVE does. Each value is applied through the keypad and read
back from the mod's own state (tone_steps_xt3, xp4/tone_steps.c). With HIGHLIGHT TONE at +1.5 the REC screen's tone
build reaches the merge hook, which blends stock's +1 and +2 curves (the hook's own counters)."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav, focal_tone_curve as tone
from tools.walkthroughs.target import built

# The rows that open the screen with the two scales: one for both with tone-curve, else stock's two.
ROWS = ('TONE CURVE',) * 2 if built('tone-curve') else tone.ROWS
# struct tone_steps_xp4: enabled[2], value[2], calls, blends, stale, last_family, last_shadow, last_highlight
ENABLED, VALUE, CALLS, BLENDS, STALE, LAST_SHADOW, LAST_HIGHLIGHT = 0, 8, 16, 20, 24, 32, 36


def _field(camera, offset):
    return struct.unpack('<i', camera.read(camera.mod_address('tone_steps_xt3') + offset, 4))[0]


def _extra(camera, axis):
    """0 while a stock value is current, else the mod's extra key (10 = +3.5 .. 15 = -1.5)."""
    return _field(camera, VALUE + 4 * axis) if _field(camera, ENABLED + 4 * axis) else 0


@walkthrough('Choose HIGHLIGHT TONE and SHADOW TONE half steps on the X-T3', role='test')
def tone_steps_rows(camera, guide):
    nav.open_page(camera)
    for axis in (0, 1):
        tone.open_screen(camera, ROWS[axis])
        tone.walk_axis(camera, guide, axis)
        tone.move_to(camera, axis, 0)
        tone.close_screen(camera, 'menu_ok', 0, 0, ROWS[axis])
    nav.close_page(camera)
    assert camera.focal_health().error == 0


def _highlight(camera, value):
    """HIGHLIGHT TONE to `value`, in half steps, from the open menu page."""
    tone.open_screen(camera, ROWS[0])
    tone.move_to(camera, 0, value)
    tone.close_screen(camera, 'menu_ok', value, 0, ROWS[0])


@walkthrough('HIGHLIGHT TONE +1.5 blends the +1 and +2 curves on the X-T3', role='test')
def tone_steps_blend(camera, guide):
    """+1, +1.5 and +1 again: stock's value stays +1 (key 3) throughout, and live view still rebuilds each time, with
    the blend only at +1.5."""
    nav.open_page(camera)
    calls = _field(camera, CALLS)
    _highlight(camera, 2)
    camera.wait_until(lambda: _field(camera, CALLS) > calls, 'a merge at HIGHLIGHT TONE +1')
    blends = _field(camera, BLENDS)
    with guide.step('Choose HIGHLIGHT TONE +1.5'):
        _highlight(camera, 3)
    assert _extra(camera, 0) == 12, _extra(camera, 0)
    camera.wait_until(lambda: _field(camera, BLENDS) > blends and _field(camera, LAST_HIGHLIGHT) == 3,
                      'a merge blended at HIGHLIGHT TONE +1.5')
    # SHADOW stayed at 0 (key 4)
    assert _field(camera, LAST_SHADOW) == 4, _field(camera, LAST_SHADOW)
    calls, blends = _field(camera, CALLS), _field(camera, BLENDS)
    with guide.step('Choose HIGHLIGHT TONE +1'):
        _highlight(camera, 2)
    assert _extra(camera, 0) == 0, _extra(camera, 0)
    camera.wait_until(lambda: _field(camera, CALLS) > calls, 'a merge at HIGHLIGHT TONE +1 again')
    assert _field(camera, BLENDS) == blends, (_field(camera, BLENDS), blends)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
