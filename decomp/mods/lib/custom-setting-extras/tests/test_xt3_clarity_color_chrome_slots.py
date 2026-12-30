"""X-T3 CLARITY and FX BLUE follow unstamped custom banks."""
from pathlib import Path
import struct

import pytest
from decomp.mods.lib.custom_setting_extras.tests.xt3_slots_harness import RECALL, SAVE, build_camera, fnv1a, put, run, slot_image, slot_records

MODS = Path(__file__).resolve().parents[3]
CLARITY_HASH, BLUE_HASH = fnv1a('clarity'), fnv1a('color_chrome_blue')

pytestmark = pytest.mark.timeout(3000)


@pytest.fixture(scope='module')
def camera():
    return build_camera([MODS / 'clarity', MODS / 'color-chrome'])


def mine(records):
    """The records of the two mods under test; the fixture registers one more value."""
    return sorted(r for r in records if r[0] in (CLARITY_HASH, BLUE_HASH))


def values(camera):
    return (struct.unpack('<i', camera.read(camera.mod_address('clarity_value'), 4))[0],
            struct.unpack('<i', camera.read(camera.mod_address('color_chrome_blue'), 4))[0])


def test_clarity_and_fx_blue_follow_custom_settings(camera):
    c1, c2 = 0, 1
    put(camera, 'clarity_value', 3)
    put(camera, 'color_chrome_blue', 1)
    run(camera, SAVE, c1)
    put(camera, 'clarity_value', -2)
    put(camera, 'color_chrome_blue', 2)
    run(camera, SAVE, c2)

    put(camera, 'clarity_value', 0)
    put(camera, 'color_chrome_blue', 0)
    run(camera, RECALL, c1)
    assert values(camera) == (3, 1)
    run(camera, RECALL, c2)
    assert values(camera) == (-2, 2)

    def stored():
        data = slot_image(camera)
        return data is not None and mine(slot_records(data)[1]) == sorted([(CLARITY_HASH, -2), (BLUE_HASH, 2)])
    camera.wait_until(stored, 'settings with C2')
    records = slot_records(slot_image(camera))
    assert mine(records[0]) == sorted([(CLARITY_HASH, 3), (BLUE_HASH, 1)])
    assert mine(records[1]) == sorted([(CLARITY_HASH, -2), (BLUE_HASH, 2)])

