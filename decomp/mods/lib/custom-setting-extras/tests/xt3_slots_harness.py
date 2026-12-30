"""Shared driver for the X-T3 5.11 custom-setting tests: a cold boot with the fixture mod beside the mods
under test, the fixture's mailbox that runs the real stock save, recall, edit-load and profile-copy
routines on the UI task, and a reader for the custom slots in SETTINGS.JSN."""
from pathlib import Path
import json
import struct
import tempfile

FIXTURE = Path(__file__).resolve().parent / 'fixture'
SAVE, RECALL, EDIT_LOAD, DEFAULTS, FILM = 1, 2, 3, 4, 5
NONE = 7        # custom_setting_recall's "no custom setting"


def fnv1a(text):
    h = 2166136261
    for byte in text.encode():
        h = ((h ^ byte) * 16777619) & 0xffffffff
    return h or 1


def build_camera(mod_paths):
    """Boot the X-T3 5.11 with the fixture and mod_paths (paths of mod directories)."""
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    work = Path(tempfile.mkdtemp(prefix='custom-extras-'))
    mods, card = work / 'mods', work / 'card'
    xp4_mods.request_build('xt3-511', ['fujimod', str(FIXTURE), *map(str, mod_paths)], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    return catalog.implementation('camera')(inventory, work / 'run', catalog=catalog)


def put(camera, name, value):
    camera.board.write_memory(camera.mod_address(name), struct.pack('<i', value))


def live(camera):
    return struct.unpack('<i', camera.read(camera.mod_address('fixture_live'), 4))[0]


def run(camera, command, slot):
    """Run one stock operation through the mailbox and wait for it to finish."""
    done = camera.mod_value('fixture_done')
    put(camera, 'fixture_slot', slot)
    put(camera, 'fixture_command', command)
    camera.press('back', until=False)
    camera.wait_until(lambda: camera.mod_value('fixture_done') > done, f'command {command} on slot {slot}')


def card_bytes(camera, path):
    """A file of the SD card, or None while it is missing or the SD host is busy."""
    from fujimod._native.emulator import NativeError
    try:
        return camera.card_file(path)
    except (OSError, KeyError, ValueError, NativeError):
        return None


def slot_image(camera):
    data = card_bytes(camera, 'FUJIMOD/SETTINGS.JSN')
    if data is None:
        return None
    try:
        return json.loads(data).get('custom_slot_extras')
    except (ValueError, AttributeError):
        return None


def slot_records(section):
    """Unqualified X-T3 records are persisted without a native stamp."""
    result = {slot: [] for slot in range(7)}
    for slot, key, value, stamp in section['records']:
        assert stamp == 0
        result[slot].append((key, value))
    return result
