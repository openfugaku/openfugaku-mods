"""X-S10 3.11: EYE SENSOR DELAY holds the eye sensor's approach key; OFF is stock.

How the guide moves an eye and counts stock polls: `emulator.viewer.xt4_212.proximity_eye`.
The approach key is 0x2c and the departure key 0x82c.

The emulator's configuration selects the proximity driver (configuration 0x11a0 == 0). A real camera's 0x11a0
has not been read. LCD/EVF switching is not checked here.

EYE SENSOR DELAY is chosen on the Focal page, which MENU/OK opens with Focalized UI linked: SET UP > SCREEN
SET-UP > EYE SENSOR DELAY, the choice applied with MENU/OK and checked in the mod's value
(`FM_EyeSensorDelay_choice`). Each choice is then checked in what stock publishes: the number of stock polls from an eye
at the sensor to the approach key is one at OFF, four to six at 0.3 SEC and seven to nine at 0.6 SEC.
"""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt4_212.proximity_eye import AWAY_STATE, Eye, glance_at, set_eye, settle

ITEM, VALUE = 'eye_sensor_delay_item', 'FM_EyeSensorDelay_choice'
ROW = 'EYE SENSOR DELAY'
OFF, SHORT, LONG = 0, 1, 2
APPROACH, DEPARTURE = 0x2c, 0x82c
SENSOR_CONFIGURE = 0x01208830   # stock's sensor configuration, the end of a restart


def choose(camera, guide, row, label):
    """SET UP > SCREEN SET-UP > EYE SENSOR DELAY on the Focal page: apply the choice `row` captioned `label`."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'SCREEN SET-UP')
    with guide.step('Choose SET UP > SCREEN SET-UP > EYE SENSOR DELAY'):
        nav.open_picker(camera, ROW)
    assert nav.picker_item(camera) == ITEM, nav.picker_item(camera)
    nav.move_choice(camera, row)
    assert nav.choice_label(camera) == label, (nav.choice_label(camera), label)
    with guide.step(f'Choose {label}'):
        nav.apply_choice(camera, row)
    nav.wait_row_shows(camera, ROW, label)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.mod_value(VALUE) == row, camera.mod_value(VALUE)


@walkthrough('A glance at the X-S10 eye sensor publishes nothing at 0.3 SEC', role='test',
             feature='eye_sensor_delay')
def glance(camera, guide):
    assert camera.mod_value(VALUE) == SHORT
    eye = Eye.of(camera, SENSOR_CONFIGURE)
    settle(eye)
    start = camera.board.virtual_ticks
    with guide.step('Hold the camera to your eye for one sensor poll, then take it away'):
        glance_at(eye)
        eye.run_polls(6, 'the eye task to see the eye leave')
    assert eye.stock_state() == AWAY_STATE, eye.stock_state()
    keys = eye.keys(start)
    assert keys == [], keys


# Stock publishes in the first poll that sees the eye. The mod holds the key for 300 or 600 ms (three or six 100 ms
# polls) and publishes it from the scan its timer requests, itself a poll.
POLLS = {SHORT: (4, 6), LONG: (7, 9)}


def _steady_eye(camera, guide, choice):
    """An eye that stays: the approach key arrives in one of the polls POLLS gives `choice`, the departure at once."""
    first, last = POLLS[choice]
    eye = Eye.of(camera, SENSOR_CONFIGURE)
    settle(eye)
    start = camera.board.virtual_ticks
    with guide.step('Hold the camera to your eye'):
        set_eye(camera, True)
        eye.run_polls(last + 1, 'the eye task to publish the approach')
    keys = eye.keys(start)
    assert [key for key, *_ in keys] == [APPROACH], keys
    assert first <= keys[0][1] <= last, keys
    with guide.step(f'The approach key arrives in poll {keys[0][1]} after the eye, {keys[0][2]} ticks later'):
        pass
    eye.clear_of_restart(4)                 # the steps above took camera time
    away = camera.board.virtual_ticks
    with guide.step('Take the camera from your eye'):
        set_eye(camera, False)
        eye.run_polls(3, 'the eye task to see the eye leave')
    keys = eye.keys(away)
    assert [key for key, *_ in keys] == [DEPARTURE], keys
    assert keys[0][1] <= 1, keys
    with guide.step(f'The departure key arrives in poll {keys[0][1]}, {keys[0][2]} ticks after the eye left'):
        pass


@walkthrough('A steady eye publishes the approach 0.3 s late at 0.3 SEC; the departure is stock-fast',
             role='test', feature='eye_sensor_delay')
def steady_eye(camera, guide):
    assert camera.mod_value(VALUE) == SHORT
    _steady_eye(camera, guide, SHORT)


@walkthrough('Choose 0.6 SEC, then 0.3 SEC: a steady eye publishes the approach that much later', role='test',
             feature='eye_sensor_delay')
def both_delays(camera, guide):
    for choice, label in ((LONG, '0.6 SEC'), (SHORT, '0.3 SEC')):
        choose(camera, guide, choice, label)
        camera.verify_option(ITEM, choice, lambda camera, guide, choice=choice: _steady_eye(camera, guide, choice))


@walkthrough('EYE SENSOR DELAY OFF: a glance publishes the approach and departure like stock', role='test',
             feature='eye_sensor_delay')
def off_is_stock(camera, guide):
    choose(camera, guide, OFF, 'OFF')

    def like_stock(camera, guide):
        eye = Eye.of(camera, SENSOR_CONFIGURE)
        settle(eye)
        start = camera.board.virtual_ticks
        with guide.step('Hold the camera to your eye for one sensor poll, then take it away'):
            glance_at(eye)
            eye.run_polls(3, 'the eye task to see the eye leave')
        keys = eye.keys(start)
        assert [key for key, *_ in keys] == [APPROACH, DEPARTURE], keys
        assert keys[0][1] <= 1, keys
        with guide.step(f'Stock timing: the approach key arrives in poll {keys[0][1]}, the departure in poll '
                        f'{keys[1][1]}'):
            pass
    camera.verify_option(ITEM, OFF, like_stock)
    choose(camera, guide, SHORT, '0.3 SEC')
