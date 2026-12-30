"""X-T3 5.11: IMAGE QUALITY SETTING > TONE CURVE in the Focal menu. The row replaces HIGHLIGHT TONE and SHADOW TONE and
shows both values; its screen sets HIGHLIGHTS (left) and SHADOWS (right), +4 down to -2 on each, in half steps in a
build with tone-steps and in whole steps without. Every value is set through the keypad and read back from the stock
setting and tone-steps' own state (emulator/viewer/xt3_511/focal_tone_curve.py). MENU/OK keeps the values and BACK
restores the ones the screen opened with."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav, focal_tone_curve as tone
from tools.walkthroughs.applicability import needs_capability
from tools.walkthroughs.target import built

HALF_STEPS = built('tone-steps')
# What the second guide keeps, then changes and cancels, in the screen's units: +1.5 and -0.5 with half steps.
KEPT, CHANGED = ((3, -1), (4, -4)) if HALF_STEPS else ((2, -1), (4, 1))


def _open(camera):
    nav.open_page(camera)
    labels = nav.row_labels(camera)
    # the image carries tone-curve, which replaces both stock rows with one
    assert 'TONE CURVE' in labels and 'HIGHLIGHT TONE' not in labels and 'SHADOW TONE' not in labels, labels
    nav.goto_row(camera, 'TONE CURVE')
    nav.wait_row_shows(camera, 'TONE CURVE', 'H0 S0')
    assert tone.unit(camera) == (2 if HALF_STEPS else 1)


def _close(camera):
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('Choose TONE CURVE HIGHLIGHTS and SHADOWS on the X-T3', role='test')
def tone_curve_screen(camera, guide):
    _open(camera)
    tone.open_screen(camera)
    tone.check(camera, 0, 0)
    for axis in (0, 1):
        tone.walk_axis(camera, guide, axis)
    tone.move_to(camera, 1, -1)
    tone.move_to(camera, 0, 3)
    with guide.step('Press MENU/OK to keep TONE CURVE'):
        tone.close_screen(camera, 'menu_ok', 3, -1)
    with guide.step('Reopen TONE CURVE'):
        tone.open_screen(camera)
    tone.check(camera, 3, -1)
    tone.close_screen(camera, 'back', 3, -1)
    _close(camera)


@walkthrough('Cancel TONE CURVE on the X-T3', role='test')
def tone_curve_cancel(camera, guide):
    _open(camera)
    tone.open_screen(camera)
    for axis in (0, 1):
        tone.move_to(camera, axis, KEPT[axis])
    with guide.step(f'Keep TONE CURVE {tone.summary(camera, *KEPT)}'):
        tone.close_screen(camera, 'menu_ok', *KEPT)
    tone.open_screen(camera)
    with guide.step(f'Change TONE CURVE to {tone.summary(camera, *CHANGED)}'):
        for axis in (0, 1):
            tone.move_to(camera, axis, CHANGED[axis])
    with guide.step('Press DISP/BACK to restore TONE CURVE'):
        tone.close_screen(camera, 'back', *KEPT)
    _close(camera)


@walkthrough('Half-press the shutter button in TONE CURVE on the X-T3', role='test')
def tone_curve_half_press(camera, guide):
    """The shutter button closes the menu and restores the values the screen opened with, half steps included."""
    _open(camera)
    tone.open_screen(camera)
    for axis in (0, 1):
        tone.move_to(camera, axis, KEPT[axis])
    tone.close_screen(camera, 'menu_ok', *KEPT)
    tone.open_screen(camera)
    for axis in (0, 1):
        tone.move_to(camera, axis, CHANGED[axis])
    with guide.step('Half-press the shutter button to restore TONE CURVE'):
        camera.half_press_shutter(until=lambda: tone.state(camera).open == 0)
    tone.check(camera, *KEPT)
    assert camera.focal_health().error == 0


def _height(camera, axis, value):
    """The screen y of `value` on the scale the page drew: tc_touch[axis] is {item, caption_y, caption_size, scale_top,
    scale_bottom}."""
    item, _, _, top, bottom = struct.unpack('<I4f', camera.read(nav.local_symbol(camera, 'tc_touch') + 20 * axis, 20))
    assert item == axis and bottom > top, (item, top, bottom)
    unit = tone.unit(camera)
    return top + (tone.HIGHEST * unit - value) * (bottom - top) / ((tone.HIGHEST - tone.LOWEST) * unit)


@needs_capability('touchscreen')
@walkthrough('Turn the command dials and tap TONE CURVE on the X-T3', role='test')
def tone_curve_dials_and_touch(camera, guide):
    _open(camera)
    tone.open_screen(camera)
    # The front dial steps HIGHLIGHTS, the rear dial the chosen scale. One positive step of the board's dial arrives
    # as CMD2_L, one step down, from the front dial and as CMD_LEFT, one step up, from the rear dial.
    for control, axis, turn in (('front_command_dial', 0, -1), ('rear_command_dial', 1, 1)):
        tone.select(camera, 1)
        for direction in (1, -1, -1):
            expected = list(tone.state(camera).value)
            expected[axis] += direction
            with guide.step(f'Turn the {control.split("_")[0]} command dial: '
                            f'{tone.AXES[axis]} {tone.text(camera, expected[axis])}'):
                camera.turn_dial(control, turn * direction, until=lambda: tone.state(camera).value[axis] == expected[axis])
            tone.check(camera, *expected)
    # a tap a quarter step off a value chooses it
    spacing = _height(camera, 0, 0) - _height(camera, 0, 1)
    for axis, value, off in ((0, 3, .25), (1, 1, -.25), (0, -3, .25), (1, 0, -.25)):
        expected = list(tone.state(camera).value)
        expected[axis] = value if HALF_STEPS else max(value, tone.LOWEST)
        with guide.step(f'Tap {tone.AXES[axis]} {tone.text(camera, expected[axis])}'):
            camera.tap_screen(540 if axis else 180, round(_height(camera, axis, expected[axis]) + off * spacing))
        camera.wait_until(lambda: tone.state(camera).value[axis] == expected[axis], 'the tapped value')
        tone.check(camera, *expected)
    kept = tuple(tone.state(camera).value)
    tone.close_screen(camera, 'menu_ok', *kept)
    _close(camera)
