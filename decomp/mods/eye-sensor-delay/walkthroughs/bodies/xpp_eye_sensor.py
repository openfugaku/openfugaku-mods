"""EYE SENSOR DELAY on the X-T20: how long an eye must stay at the sensor before stock gets the approach key.

The guide moves the eye by giving the sensor part (0x39 on I2C bus 1) a new 16-bit sample with its
interrupt status bit, and by driving the sensor's active-low interrupt pad. Stock's eye task tests the pad
every 0.1 s (timer command 0x1441, 0xc76898), reads the part in eye_sensor_poll and publishes the approach
key 0x2b or the departure key 0x82b through eye_sensor_publish_key, whose calls the guide watches. Which
display shows the picture afterwards is not checked: the graph models only the rear LCD's scanout."""
import json
import os

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.settings_save import wait_loaded
from tools.walkthroughs.value_items import choose_value

ITEM = 'eye_sensor_delay_item'
# choices.h: choice index, label, saved value, seconds held.
CHOICES = ((0, 'OFF', 'off', 0), (1, '0.3 SEC', '0.3sec', .3), (2, '0.6 SEC', '0.6sec', .6))
BUS, PART = 'i2c1', 0x39
STATUS, INTERRUPT, SAMPLE = 0x13, 0x20, 0x18
PAD = (0, 6)
# Above the stock approach threshold (662) and below its departure threshold (432).
NEAR, AWAY = 1000, 100
APPROACH, DEPARTURE = 0x2b, 0x82b
# One timer period to see the eye, and as long again for the task to run.
POLL = .2


def set_eye(camera, near):
    native, sample = camera.board.native, NEAR if near else AWAY
    native.xpp_i2c_part_input(BUS, PART, SAMPLE, sample & 0xff)
    native.xpp_i2c_part_input(BUS, PART, SAMPLE + 1, sample >> 8)
    native.xpp_i2c_part_input(BUS, PART, STATUS, INTERRUPT)
    # The part holds its pad low until stock has read and cleared the interrupt.
    camera._gpio(PAD, False)
    run_for(camera, POLL)
    camera._gpio(PAD, True)


def saved_delay(camera):
    """The delay on the SD card, None while no whole save can be read. Saves omit the default."""
    section = saved_settings.section(camera, 'eye_sensor_delay', {})
    return None if section is None else section.get('delay', '0.3sec')


def watch_keys(camera):
    """Record every published key. The emulator reads this switch when the watch is installed."""
    saved = os.environ.get('XT5_WATCH_ALL')
    os.environ['XT5_WATCH_ALL'] = '1'
    try:
        camera.board.native.watch_pcs([camera.symbols['eye_sensor_publish_key']])
    finally:
        if saved is None:
            del os.environ['XT5_WATCH_ALL']
        else:
            os.environ['XT5_WATCH_ALL'] = saved


def keys(camera, since):
    """[(key, seconds after tick `since`)] of the eye sensor's keys."""
    publish = camera.symbols['eye_sensor_publish_key']
    return [(row['arguments'][0], (row['tick'] - since) / camera.ticks_per_second)
            for row in json.loads(camera.board.native.pc_entries())
            if row['pc'] == publish and row['tick'] >= since and row['arguments'][0] in (APPROACH, DEPARTURE)]


def run_for(camera, seconds):
    end = camera.board.virtual_ticks + round(seconds * camera.ticks_per_second)
    camera.wait_until(lambda: camera.board.virtual_ticks >= end, 'the eye sensor', seconds=seconds + 1)


def look(camera, seconds):
    """Hold an eye at the sensor for `seconds`, take it away, and return the keys stock was given."""
    since = camera.board.virtual_ticks
    set_eye(camera, True)
    run_for(camera, max(seconds - POLL, 0))
    set_eye(camera, False)
    run_for(camera, 5 * POLL)
    return keys(camera, since)


@walkthrough('Hold the camera to the eye with every EYE SENSOR DELAY')
def delays(camera, guide):
    camera.set_focus_mode('mf')
    wait_loaded(camera)
    watch_keys(camera)
    first = look(camera, 1)  # stock starts from an eye away
    guide.report['eye_sensor_start'] = first
    for index, label, saved, delay in (CHOICES[2], CHOICES[0], CHOICES[1]):
        choose_value(camera, guide, ITEM, index, f'EYE SENSOR DELAY {label}')

        def verify(camera, guide, index=index, label=label, saved=saved, delay=delay):
            camera.return_to_shooting()
            camera.wait_until(lambda: saved_delay(camera) == saved, f'{label} saved', seconds=15)
            held = look(camera, delay + 3 * POLL)
            glance = look(camera, delay / 2) if delay else []
            guide.report.setdefault('eye_sensor_keys', {})[label] = dict(held=held, glance=glance)
            assert [key for key, _ in held] == [APPROACH, DEPARTURE], (label, held)
            assert delay <= held[0][1] <= delay + 2 * POLL, (label, held)
            # An eye that leaves before the delay ends gives stock no key at all.
            assert glance == [], (label, glance)
            with guide.step(f'EYE SENSOR DELAY is {label}'):
                assert camera.word('FM_EyeSensorDelay_choice') == index

        camera.verify_option(ITEM, index, verify)
