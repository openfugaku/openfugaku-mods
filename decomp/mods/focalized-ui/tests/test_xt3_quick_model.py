"""X-T3 5.11 emulator coverage for the stock Q menu model (lib focal/xpp-menu-model, Q tiles).

One cold boot to REC with the focal-xt3-menu-probe mod; MENU/OK makes the probe read the 16 Q
tiles from the live stock tables (setp 0x241 + slot, conv join, QUICK_SELECTABLE popup). The test
checks the default layout's titles, properties, current values and choices, and
dumps the readout to out/xt3_quick_model/ (or $XT3_QUICK_MODEL_OUT) as quick_model.json.
"""
import json
import os
import struct
import tempfile
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]
OUT = Path(os.environ.get('XT3_QUICK_MODEL_OUT', ROOT / 'out' / 'xt3_quick_model'))
TILES, LABEL = 16, 48

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(3000),
              pytest.mark.timeout(3000)]

# Slot, function key, property, title, and expected text where it is fixed.
DEFAULT_LAYOUT = {
    0: (0x11, 45, 'SELECT CUSTOM SETTING', ''),
    1: (0x14, 856, 'AF MODE', None),
    2: (0x05, 781, 'DYNAMIC RANGE', None),
    3: (0x07, 654, 'WHITE BALANCE', 'AUTO'),
    4: (0x0c, 658, 'NOISE REDUCTION', None),
    5: (0x00, 725, 'IMAGE SIZE', None),
    6: (0x01, 730, 'IMAGE QUALITY', 'FINE'),
    7: (0x03, 764, 'FILM SIMULATION', '\uf06f/STANDARD'),
    8: (0x08, 798, 'HIGHLIGHT TONE', None),
    9: (0x09, 800, 'SHADOW TONE', None),
    10: (0x0a, 794, 'COLOR', None),
    11: (0x0b, 796, 'SHARPNESS', None),
    12: (0x27, 904, 'SELF-TIMER', 'OFF'),
    13: (0x1b, 1245, 'FACE/EYE DETECTION SETTING', ''),
    14: (0x53, 1547, 'FLASH FUNCTION SETTING', ''),
    15: (0x4d, 70, 'LCD BRIGHTNESS', '0'),
}
# The icon-only popups give the tile its choices and current index.
POPUP_CHOICES = {0: (8, 7), 13: (5, 4), 14: (4, 0)}


def text(raw):
    return raw.split(b'\0', 1)[0].decode('utf-8')


def read_probe(camera):
    address = camera.mod_address('FocalXt3Quick_probe')
    data = camera.read(address, 4 + 6 * 4 * TILES + 2 * TILES * LABEL)
    ready, = struct.unpack_from('<I', data)
    at = 4
    columns = []
    for _ in range(6):
        columns.append(struct.unpack_from(f'<{TILES}I', data, at))
        at += 4 * TILES
    resolved, function, prop, enumerated, choices, current = columns
    titles = [text(data[at + i * LABEL:at + (i + 1) * LABEL]) for i in range(TILES)]
    at += TILES * LABEL
    values = [text(data[at + i * LABEL:at + (i + 1) * LABEL]) for i in range(TILES)]
    return dict(ready=ready, tiles=[
        dict(slot=i, resolved=resolved[i], function=function[i], property=prop[i],
             enumerated=enumerated[i], choices=choices[i], current=current[i],
             title=titles[i], value=values[i]) for i in range(TILES)])


@pytest.fixture(scope='module')
def camera():
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-quick-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', ['fujimod', 'focal-xt3-menu-probe'], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    return catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog)


def test_xt3_quick_model_reads_the_default_layout(camera):
    camera.press('menu_ok', until=lambda: read_probe(camera)['ready'] == 1,
                 description='the Q tiles to be read')
    probe = read_probe(camera)
    (OUT / 'quick_model.json').write_text(json.dumps(probe, indent=1))
    for tile in probe['tiles']:
        print('QUICK_TILE', tile)
    for slot, (function, prop, title, value) in DEFAULT_LAYOUT.items():
        tile = probe['tiles'][slot]
        assert tile['resolved'] == 1, tile
        assert (tile['function'], tile['property']) == (function, prop), tile
        assert tile['title'] == title, tile
        if value is not None:
            assert tile['value'] == value, tile
        assert tile['enumerated'] == 1 and 0 <= tile['current'] < tile['choices'], tile
        if slot in POPUP_CHOICES:
            assert (tile['choices'], tile['current']) == POPUP_CHOICES[slot], tile
        else:
            assert tile['value'], tile
