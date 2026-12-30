"""The stock value tables that check.c uses are the X-S20 3.30 image's, and the provider's ids name them."""

import json
import re
import struct
from pathlib import Path

from tools.bringup.locators.firmware_image import FirmwareImage

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[6]
TABLE_POINTERS = 0x01BC82D8
NO_VALUE = 0x7FFFFFFE


def fixture_rows():
    text = (HERE / "stub/tables.h").read_text()
    return {
        name: [tuple(int(value, 0) for value in row.split(",")) for row in re.findall(r"\{([^}]*)\}", body)]
        for name, body in re.findall(r"#define TABLE_(\w+)_ROWS \\\n(.*?)\n\n", text, re.S)
    }


def image_rows(firmware, setting):
    (pointer,) = struct.unpack("<Q", firmware.read(TABLE_POINTERS + 8 * setting, 8))
    rows = []
    while True:
        row = struct.unpack("<4i", firmware.read(pointer + 16 * len(rows), 16))
        rows.append(row)
        if row == (0xFFFF,) * 4:
            return rows


def test_fixture_rows_equal_the_image_and_target_fields_name_them():
    firmware = FirmwareImage("xs20-330")
    target = json.loads((ROOT / "decomp/mods/targets/xs20-330.json").read_text())
    ids = {"COLOR": "setting_color", "SHARPNESS": "setting_sharpness",
           "HIGHLIGHT_TONE": "setting_highlight_tone", "SHADOW_TONE": "setting_shadow_tone"}
    text = (HERE / "stub/tables.h").read_text()
    tables = fixture_rows()
    assert set(tables) == set(ids)
    for name, field in ids.items():
        setting = int(target[field], 0)
        assert int(re.search(rf"TABLE_{name}_ID (\w+)", text).group(1), 0) == setting
        assert tables[name] == image_rows(firmware, setting)
        # Every offered row carries a number in column 3, tenths of a step.
        offered = [row[3] for row in tables[name][:-1] if row[3] != NO_VALUE]
        assert offered == sorted(offered, reverse=True) and all(value % 5 == 0 for value in offered)
