"""X-T3 recalls unstamped values after native save and edit open."""
import pytest
from decomp.mods.lib.custom_setting_extras.tests.xt3_slots_harness import (DEFAULTS, EDIT_LOAD, NONE, RECALL, SAVE, build_camera, fnv1a, live, put, run,
                                                                           slot_image, slot_records)

KEY_HASH = fnv1a('fixture_value')

pytestmark = pytest.mark.timeout(3000)


@pytest.fixture(scope='module')
def camera():
    return build_camera([])


def test_unstamped_values_follow_native_bank_operations(camera):
    c1, c2, c3 = 0, 1, 2
    put(camera, 'fixture_live', 3)
    run(camera, SAVE, c1)
    put(camera, 'fixture_live', -4)
    run(camera, SAVE, c2)
    put(camera, 'fixture_live', 99)

    def saved():
        data = slot_image(camera)
        if data is None:
            return False
        records = slot_records(data)
        return records[0] == [(KEY_HASH, 3)] and records[1] == [(KEY_HASH, -4)]

    camera.wait_until(saved, 'settings with both unstamped banks')

    for command, slot, expected in (
        (RECALL, c1, 3), (RECALL, c2, -4), (RECALL, c3, 7),
        (EDIT_LOAD, c1, 3), (RECALL, NONE, 3), (RECALL, c1, 3),
    ):
        run(camera, command, slot)
        assert live(camera) == expected

    run(camera, EDIT_LOAD, c1)
    run(camera, DEFAULTS, c1)

    def saved_defaults():
        data = slot_image(camera)
        if data is None:
            return False
        records = slot_records(data)
        return records[c1] == [(KEY_HASH, 7)] and records[c2] == [(KEY_HASH, -4)]

    camera.wait_until(saved_defaults, 'settings with C1 defaults and the preserved C2 value')
