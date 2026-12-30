"""X-T30 2.01: EYE SENSOR DELAY holds the eye sensor's approach key; OFF is stock.

How the guides move an eye and count stock polls: `emulator.viewer.xt4_212.proximity_eye`. The X-T30 has the X-S10's
sensor with the X-T20's keys, 0x2b for the approach and 0x82b for the departure.

EYE SENSOR DELAY is a row of the stock SET UP > SCREEN SET-UP list, chosen with the focus lever and MENU/OK and checked
in the mod's value (`FM_EyeSensorDelay_choice`). LCD/EVF switching is not checked here.
"""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212.proximity_eye import AWAY_STATE, Eye, glance_at, set_eye, settle
from emulator.viewer.xt4_212.stock_menu import StockMenu, apply_menu_choice

ITEM, VALUE = 'eye_sensor_delay_item', 'FM_EyeSensorDelay_choice'
OFF, SHORT, LONG = 0, 1, 2
LABELS = ('OFF', '0.3 SEC', '0.6 SEC')
APPROACH, DEPARTURE = 0x2b, 0x82b
SENSOR_CONFIGURE = 0x010a1338   # stock's sensor configuration, the end of a restart
# The poll that publishes the approach of a steady eye. Stock publishes in the first poll that sees it. The mod holds the
# key for 300 or 600 ms (three or six polls) and publishes from the scan its timer requests, itself a poll.
APPROACH_POLLS = {OFF: (0, 1), SHORT: (4, 6), LONG: (7, 9)}


def choose(camera, guide, *choices):
    """SET UP > SCREEN SET-UP > EYE SENSOR DELAY: apply each of `choices`, checking the mod's value after each."""
    for choice in choices:
        apply_menu_choice(camera, guide, ITEM, choice, LABELS[choice])
        assert camera.mod_value(VALUE) == choice, camera.mod_value(VALUE)
    StockMenu(camera).close()


def check_glance(camera, guide, expected):
    """An eye at the sensor for one stock poll publishes exactly the `expected` keys."""
    eye = Eye.of(camera, SENSOR_CONFIGURE)
    settle(eye)
    start = camera.board.virtual_ticks
    with guide.step('Hold the camera to your eye for a moment, then take it away'):
        glance_at(eye)
        eye.run_polls(8, 'the eye task to see the eye leave')
    assert eye.stock_state() == AWAY_STATE, eye.stock_state()
    keys = eye.keys(start)
    assert [key for key, *_ in keys] == expected, keys


def check_steady_eye(camera, guide, choice):
    """A steady eye publishes the approach after the choice's delay, and the departure as fast as stock."""
    eye = Eye.of(camera, SENSOR_CONFIGURE)
    settle(eye)
    first, last = APPROACH_POLLS[choice]
    start = camera.board.virtual_ticks
    with guide.step('Hold the camera to your eye'):
        set_eye(camera, True)
        eye.run_polls(last + 1, 'the eye task to publish the approach')
    keys = eye.keys(start)
    assert [key for key, *_ in keys] == [APPROACH], keys
    assert first <= keys[0][1] <= last, keys
    eye.clear_of_restart(4)                 # the step above took camera time
    away = camera.board.virtual_ticks
    with guide.step('Take the camera from your eye'):
        set_eye(camera, False)
        eye.run_polls(3, 'the eye task to see the eye leave')
    keys = eye.keys(away)
    assert [key for key, *_ in keys] == [DEPARTURE], keys
    assert keys[0][1] <= 1, keys


@walkthrough('Choose every EYE SENSOR DELAY on the X-T30', role='test', feature='eye_sensor_delay')
def every_choice(camera, guide):
    assert camera.mod_value(VALUE) == SHORT
    choose(camera, guide, OFF, LONG, SHORT)


@walkthrough('A glance at the X-T30 eye sensor publishes nothing at 0.3 SEC', role='test', feature='eye_sensor_delay')
def glance(camera, guide):
    assert camera.mod_value(VALUE) == SHORT
    check_glance(camera, guide, [])


@walkthrough('A steady eye publishes the X-T30 approach 0.3 s late at 0.3 SEC', role='test', feature='eye_sensor_delay')
def steady_eye(camera, guide):
    assert camera.mod_value(VALUE) == SHORT
    check_steady_eye(camera, guide, SHORT)


@walkthrough('EYE SENSOR DELAY 0.6 SEC on the X-T30 ignores a glance and publishes a steady eye 0.6 s late', role='test',
             feature='eye_sensor_delay')
def long_delay(camera, guide):
    choose(camera, guide, LONG)
    check_glance(camera, guide, [])
    check_steady_eye(camera, guide, LONG)


@walkthrough('EYE SENSOR DELAY OFF on the X-T30 publishes the approach and departure like stock', role='test',
             feature='eye_sensor_delay')
def off_is_stock(camera, guide):
    choose(camera, guide, OFF)
    check_glance(camera, guide, [APPROACH, DEPARTURE])
    check_steady_eye(camera, guide, OFF)
