"""tone-curve on the X-S10 3.11 (../../xp4/tone_curve.c with the target's XPP_TONE_CURVE_HALF_KEYS): the static
facts its defines rest on; no build and no firmware execution. The card build is checked by the X-S10 walkthroughs
(walkthroughs/bodies/xs10/stock_menu.py).

- The target defines match the image: RECMENU_IMAGE_TBL's row XPP_TONE_CURVE_ROW_HIGHLIGHT (= _SHADOW, one combined
  row) leads to the TONE CURVE table, and the two settings' conversion tables are the 13 half steps +4 .. -2 in row
  order, which is the key setp_effective_get returns and setp_apply_row takes (tone_curve_xpp.h)."""
import json
from pathlib import Path
import struct

import pytest
from tools import stock_facts

MODS = Path(__file__).resolve().parents[3]
MOD = MODS / 'tone-curve'
FIRMWARE = 'xs10-311'
TARGET = json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())
DEFINES = {name: int(value, 16) for name, value in TARGET['defines'].items() if isinstance(value, str)}
CONV_ROW = struct.Struct('<4i')
END = 0xffff


def _symbols():
    from tools import firmware_registry as registry
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())
    return {name: row['address'] for name, row in facts['facts']['mod_symbols']['value']['symbols'].items()}


@pytest.fixture(scope='module')
def xs10_image():
    from decomp.mods.lib.films.xt3 import curve_registry
    try:
        return curve_registry.firmware_reader(FIRMWARE)
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def _word(xs10_image, address):
    return struct.unpack('<I', xs10_image(address, 4))[0]


def test_one_combined_row_with_half_keys():
    assert DEFINES['XPP_TONE_CURVE_ROW_HIGHLIGHT'] == DEFINES['XPP_TONE_CURVE_ROW_SHADOW']
    assert DEFINES['XPP_TONE_CURVE_HALF_KEYS'] == 1 and DEFINES['XPP_TONE_CURVE_STOCK_RANGE'] == 1
    for switch in ('XPP_MENU_ROW_GREY', 'XPP_MENU_ROW_HIDE', 'XPP_MENU_RELABEL'):
        assert DEFINES[switch] == 1, switch


def test_the_combined_row_leads_to_the_tone_curve_table(xs10_image):
    symbols = _symbols()
    end = int(TARGET['menu_layout']['row_end'], 16)
    rows, at = {}, symbols['recmenu_image_rows']
    while (key := _word(xs10_image, at)) != end and len(rows) < 64:
        rows[key] = _word(xs10_image, at + 4)
        at += 8
    child = rows[DEFINES['XPP_TONE_CURVE_ROW_HIGHLIGHT']]
    # RECMENU_TONE_TBL: the table's property (u16 at +4) is TONE CURVE's, 0x46f, next to the two settings.
    assert struct.unpack('<H', xs10_image(child + 4, 2))[0] == 0x46f


def test_both_settings_keep_half_steps_in_row_order(xs10_image):
    tables = _symbols()['setp_conv_tables']
    for setting in ('XPP_SETP_HIGHLIGHT', 'XPP_SETP_SHADOW'):
        table = _word(xs10_image, tables + 4 * DEFINES[setting])
        rows = []
        while (row := CONV_ROW.unpack(xs10_image(table + CONV_ROW.size * len(rows), CONV_ROW.size)))[0] != END:
            rows.append(row)
        # Row index k holds +4 - k/2 (column 3 in tenths): tone_curve_half_of_key(k) = 8 - k half steps.
        assert [row[3] for row in rows] == list(range(40, -25, -5)), setting
