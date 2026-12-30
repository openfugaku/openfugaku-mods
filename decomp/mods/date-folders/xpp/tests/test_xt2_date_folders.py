"""date-folders on the X-T2 4.41: with DATE FOLDERS ON (seeded in FUJIMOD/SETTINGS.JSN), a still
on an empty card opens today's NNN_MMDD folder, a still after a restart carries on today's
folder, and a still on a card whose newest folder is a plain _FUJI one opens the next number.

The camera is the shared X-Processor Pro walkthrough driver (emulator.viewer.xpp) booted from
the mod card: native inputs only, no guest memory written. The date is the board's declared
clock (sd-volume-name's card_camera.declared_clock).
"""
import contextlib
import json
import sys
from datetime import datetime, timedelta
from pathlib import Path

import pytest

from tools import firmware_registry as registry

FIRMWARE = 'xt2-441'
MOD = Path(__file__).resolve().parents[1]
SETTINGS = {'FUJIMOD/SETTINGS.JSN': b'{"save_data": {"date_folders": true}}'}
VOLUME_TESTS = MOD.parents[1] / 'sd-volume-name/xpp/tests'

from decomp.mods.sd_volume_name.xpp.tests import card_camera  # noqa: E402


def _unavailable():
    reason = card_camera.available()
    if reason:
        return reason
    if not registry.source_path(registry.load(FIRMWARE)).is_file():
        return 'X-T2 4.41 firmware is not provisioned'
    return None


pytestmark = pytest.mark.skipif(_unavailable() is not None,
                                reason='needs xt2-441 and Arm GNU 13.2.Rel1')


class Guide:
    """The guide surface take_photo reports to, without a recording."""
    report = {'fixtures': []}

    def input(self, *arguments):
        return 0

    def frame(self, *arguments):
        pass

    def action(self):
        return contextlib.nullcontext()


@pytest.fixture(scope='module')
def ffboot(tmp_path_factory):
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    root = tmp_path_factory.mktemp('date-folders-xt2')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request((MOD,), target=FIRMWARE, region='located-0'))
    xpp_mods.compose_card(FIRMWARE, build, root / 'card')
    return (root / 'card/ffboot.bin').read_bytes()


@pytest.fixture(scope='module')
def photo(tmp_path_factory):
    """A stock X-T2 JPEG, to seed earlier folders with real pictures."""
    cam = camera(tmp_path_factory.mktemp('stock-photo'), None, {})
    try:
        cam.take_photo()
        return bytes(cam.card_file('DCIM/100_FUJI/DSCF0001.JPG'))
    finally:
        cam.board.close()


def camera(tmp_path, ffboot, files):
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xpp.walkthrough import XppCamera

    class Inventory:
        manifest = {'mode': 'stock'}

    cam = XppCamera(Inventory(), tmp_path, catalog=CameraCatalog.load(FIRMWARE, entry=registry.load(FIRMWARE)),
                    ffboot=ffboot, card_files=files)
    cam.guide = Guide()
    cam._start_tick = cam.board.virtual_ticks
    return cam


def paths(cam):
    def walk(rows):
        for row in rows:
            yield row['path']
            yield from walk(row.get('children', []))
    return sorted(path for path in walk(json.loads(cam.board.native.card_tree('sd')).get('entries', []))
                  if path.startswith('/DCIM/'))


def today(cam, ffboot):
    seconds, ticks = card_camera.declared_clock(FIRMWARE, ffboot)
    return (datetime(2000, 1, 1) + timedelta(seconds=seconds + cam.board.virtual_ticks // ticks)).strftime('%m%d')


def shoot(tmp_path, ffboot, files):
    cam = camera(tmp_path, ffboot, {**SETTINGS, **files})
    try:
        before = paths(cam)
        cam.take_photo()
        assert cam.board.failure is None
        return before, paths(cam), today(cam, ffboot)
    finally:
        cam.board.close()


def test_an_empty_card_gets_todays_folder(ffboot, tmp_path):
    before, after, day = shoot(tmp_path, ffboot, {})
    assert before == []
    assert after == ['/DCIM/100_' + day, f'/DCIM/100_{day}/DSCF0001.JPG']


def test_todays_folder_carries_on_after_a_restart(ffboot, photo, tmp_path):
    before, after, day = shoot(tmp_path, ffboot, {'DCIM/100_1029/DSCF0001.JPG': photo})
    assert day == '1029', 'the seeded folder names the board clock\'s day'
    assert set(after) - set(before) == {'/DCIM/100_1029/DSCF0002.JPG'}


def test_a_plain_folder_rolls_over_to_a_new_dated_folder(ffboot, photo, tmp_path):
    before, after, day = shoot(tmp_path, ffboot, {'DCIM/100_FUJI/DSCF0001.JPG': photo})
    assert set(after) - set(before) == {'/DCIM/101_' + day, f'/DCIM/101_{day}/DSCF1001.JPG'}
