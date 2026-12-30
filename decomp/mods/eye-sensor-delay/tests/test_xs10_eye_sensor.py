"""The X-S10 3.11 eye-sensor facts against the firmware image.

The target (decomp/mods/targets/xs10-311.json) declares the proximity driver's poll, its two key-publish calls, the
eye task's two poll calls, the key publisher and the register reader under the X-T20 2.11 names that
lib/input/xpp hooks. The checks read the image through the firmware
registry and fail if the declaration or the firmware drifts."""
import json
from pathlib import Path
import struct

import pytest

MODS = Path(__file__).resolve().parents[2]
from decomp.mods.lib.films.xt3 import curve_registry  # noqa: E402

FIRMWARE = 'xs10-311'
SYMBOLS = {name: int(value, 16) for name, value in
           json.loads((MODS / f'targets/{FIRMWARE}.json').read_text())['symbols'].items()}
APPROACH, DEPARTURE = 0x2c, 0x82c       # catalog EYE_SEN, event 44, and its release
# call site: (target, word)
CALLS = {
    'eye_sensor_departure_call': ('eye_sensor_publish_key', 0xeb0099ee),
    'eye_sensor_approach_call': ('eye_sensor_publish_key', 0xeb0099da),
    'eye_sensor_event_scan_call': ('eye_sensor_poll', 0xebffff51),
    'eye_sensor_timeout_scan_call': ('eye_sensor_poll', 0xebffff0d),
}


@pytest.fixture(scope='module')
def read():
    try:
        return curve_registry.firmware_reader(FIRMWARE)
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def word(read, address):
    return struct.unpack('<I', read(address, 4))[0]


def bl_target(site, instruction, kinds=(0xeb,)):
    """The target of a BL (or, with kinds, an unconditional B) at `site`."""
    assert instruction >> 24 in kinds, hex(instruction)
    offset = instruction & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return site + 8 + 4 * offset


def test_calls_reach_their_targets(read):
    for site, (target, expected) in CALLS.items():
        address = SYMBOLS[site]
        assert word(read, address) == expected, site
        assert bl_target(address, expected) == SYMBOLS[target], site


def test_publish_calls_carry_the_eye_keys(read):
    assert word(read, SYMBOLS['eye_sensor_departure_call'] - 4) == 0xe3000000 | (DEPARTURE >> 12) << 16 | DEPARTURE & 0xfff
    assert word(read, SYMBOLS['eye_sensor_approach_call'] - 4) == 0xe3a00000 | APPROACH


def test_poll_reads_the_proximity_registers(read):
    """The poll's two reader calls: status 0x13 (one byte), then the 16-bit sample at 0x18."""
    reader = SYMBOLS['eye_sensor_read_register']
    for site in (0x012091a8, 0x012091c4):
        assert bl_target(site, word(read, site)) == reader
    assert SYMBOLS['eye_sensor_poll'] < 0x012091a8 < 0x012091c4 < SYMBOLS['eye_sensor_departure_call']


def test_publisher_forwards_to_the_key_wrapper(read):
    publish = SYMBOLS['eye_sensor_publish_key']
    branches = [publish + 4 * i for i in range(5) if word(read, publish + 4 * i) >> 24 in (0xea, 0xeb)]
    assert [bl_target(site, word(read, site), (0xea, 0xeb)) for site in branches] == [0x01231440]


DEFINES = json.loads((MODS / f'targets/{FIRMWARE}.json').read_text())['defines']
TIMER = 0x012086dc      # the eye task's 100 ms timer callback: posts its timed poll to the eye queue


def test_stock_timer_posts_to_the_declared_queue(read):
    """The stock timer callback builds {u16 command, u8 source, u8 queue, u32 length, payload} on its stack with
    source dispatch_current_task and posts it with service_queue_send(queue, message): the message the mod's
    request_scan sends, here with the timed-poll command 0x1406. The mod sends the event poll FM_EYE_SENSOR_SCAN
    (0x1403, the command eye_sensor_event_scan_call serves) to FM_EYE_SENSOR_QUEUE."""
    queue = int(DEFINES['FM_EYE_SENSOR_QUEUE'], 16)
    assert int(DEFINES['FM_EYE_SENSOR_SCAN'], 16) == 0x1403
    assert word(read, TIMER + 0x0c) == 0xe3013406                       # movw r3, #0x1406
    assert bl_target(TIMER + 0x14, word(read, TIMER + 0x14)) == 0x012a54b0   # dispatch_current_task
    assert word(read, TIMER + 0x1c) == 0xe3a00000 | queue              # mov r0, #queue
    assert bl_target(TIMER + 0x34, word(read, TIMER + 0x34)) == SYMBOLS['service_queue_send']
