"""smooth-skin on the X-S10 3.11: XPP_SMOOTH_SKIN_AFTER_KEY is the stock COLOR CHROME EFFECT row.

The X-S10 has no stock SMOOTH SKIN EFFECT row. Its owner's manual lists IMAGE QUALITY SETTING as IMAGE SIZE,
IMAGE QUALITY, RAW RECORDING, FILM SIMULATION, MONOCHROMATIC COLOR, GRAIN EFFECT, COLOR CHROME EFFECT,
COLOR CHROME FX BLUE, WHITE BALANCE, DYNAMIC RANGE, D RANGE PRIORITY, TONE CURVE, ... and RECMENU_IMAGE_TBL holds
its rows in that order: row 7 is COLOR CHROME EFFECT, and row 12 is TONE CURVE, the row tone-curve hides
(XPP_TONE_CURVE_ROW_HIGHLIGHT), which pins the order."""
import json
from pathlib import Path
import struct

import pytest
from tools import stock_facts

MODS = Path(__file__).resolve().parents[2]
FIRMWARE = 'xs10-311'
TARGET = json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())
DEFINES = {name: int(value, 16) for name, value in TARGET['defines'].items() if isinstance(value, str)}


@pytest.fixture(scope='module')
def read():
    from decomp.mods.lib.films.xt3 import curve_registry
    try:
        return curve_registry.firmware_reader(FIRMWARE)
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def test_smooth_skin_follows_the_color_chrome_row(read):
    from tools import firmware_registry as registry
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())
    at = facts['facts']['mod_symbols']['value']['symbols']['recmenu_image_rows']['address']
    end = int(TARGET['menu_layout']['row_end'], 16)
    keys = []
    while (key := struct.unpack('<I', read(at, 4))[0]) != end and len(keys) < 64:
        keys.append(key)
        at += 8
    assert keys.index(DEFINES['XPP_TONE_CURVE_ROW_HIGHLIGHT']) == 11      # TONE CURVE, the 12th row
    assert keys.index(DEFINES['XPP_SMOOTH_SKIN_AFTER_KEY']) == 6          # COLOR CHROME EFFECT, the 7th row
