"""Show every value of both TONE CURVE axes, keep the last, photograph it."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.menu_labels import new_style
from . import tone_curve as tone

# Every value once per axis, in one sweep: the guide's budget is 60 CPU
# seconds, and revisiting a value would cost another press and live frame.
VALUES = (2, 1.5, 1, .5, 0, -.5, -1, -1.5, -2)


@still_capture_inputs
@walkthrough('Choose every HIGHLIGHTS and SHADOWS value', role='hero', hero=tone.tone_curve)
def tone_curve(camera, guide):
    # Reuse the tone extension's native still-engine and playback oracle.
    outcome = import_module('decomp.mods.tone-steps.walkthroughs.extended').outcome
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    tone.open_screen(camera)
    record = dict(frame=tone.live(camera), frames={}, presses=[], profile=tone.profile(camera))
    oks = tone.state(camera)['oks']
    for index, value in enumerate(VALUES):
        # Live view follows the first and last values; the values between are
        # shown on the screen, so the sweep costs one live settle per axis.
        live = index in (0, len(VALUES) - 1)
        for axis in (0, 1):
            tone.choose(camera, axis)
            for _ in range(9):
                current = tone.state(camera)['value'][axis]
                if current == value:
                    break
                direction = 'up' if current < value else 'down'
                # A press inside a value's sweep is navigation, not an option
                # of its own: only the press that reaches the value (and a
                # live-checked value's presses) gets a guide step.
                reaching = current + (0.5 if direction == 'up' else -0.5) == value
                tone.step_value(camera, guide, axis, direction, record,
                                still=False, live_check=live, step=live or reaching)
            else:
                raise AssertionError(('TONE CURVE did not reach', axis, value))
        assert tone.stock(camera) == (value, value), (value, tone.stock(camera))
    kept = (VALUES[-1], VALUES[-1])
    camera.press('menu', capture=False)
    tone.wait_screen(camera, False, track_frames=False)
    assert tone.state(camera)['oks'] == oks + 1 and tone.stock(camera) == kept
    tone.wait_idle(camera, track_frames=False)
    if not new_style(camera):
        # Stock returns to its SHOOTING MENU; let it publish before BACK, or
        # the REC capture races its first frame.
        camera.wait_until(camera.menu_is_open, 'SHOOTING MENU after MENU/OK',
                          seconds=15, track_frames=False)
    camera.return_to_shooting()
    # The still-engine oracle proves the kept tone on a real photograph.
    outcome(0, VALUES[-1])(camera, guide)