"""Run the stock value-table lookup of the X-S20 3.30 over the bound settings.

menu_setting_value_map_impl (0x012e6610) converts between numberings: with
source numbering 1 it finds the row whose column 0 equals the value and returns
the row index (numbering 0, the choice key); with source numbering 0 it takes a
row index and returns column 3 when the target numbering is 4. The provider's
tables.h rows must give the same answers as the stock code."""

import re
from pathlib import Path

import pytest

from fujimod.emulator.aarch64_harness import Aarch64DriverHarness, Aarch64Image, Aarch64Inputs
from tools.bringup.locators.firmware_image import FirmwareImage

pytestmark = pytest.mark.firmware("xs20-330")

HERE = Path(__file__).resolve().parent
VALUE_MAP = 0x012E6610
NO_VALUE_FLAG = 0x02040474
NO_VALUE = 0x7FFFFFFE


def tables():
    text = (HERE / "stub/tables.h").read_text()
    result = {}
    for name, body in re.findall(r"#define TABLE_(\w+)_ROWS \\\n(.*?)\n\n", text, re.S):
        rows = [tuple(int(value, 0) for value in row.split(",")) for row in re.findall(r"\{([^}]*)\}", body)]
        result[int(re.search(rf"TABLE_{name}_ID (\w+)", text).group(1), 0)] = rows[:-1]
    return result


def test_stock_lookup_agrees_with_the_provider_tables():
    image = FirmwareImage("xs20-330")
    inputs = Aarch64Inputs(
        (Aarch64Image("lookup", 0x012E6000, image.read(0x012E6000, 0x1000)),
         Aarch64Image("tables", 0x01770000, image.read(0x01770000, 0x01BD0000 - 0x01770000), executable=False)),
        stack=(0x380000, 0x390000), stack_pointer=0x38F000, return_address=0x3A0000, scratch=(0x3B0000, 0x3C0000))
    flag_page = (NO_VALUE_FLAG & ~0x3FFF, bytes(0x4000))
    checked = 0
    with Aarch64DriverHarness(inputs, ram_fixture=[flag_page]) as run:
        def call(*arguments):
            result = run.call(VALUE_MAP, args=arguments, max_instructions=20000,
                              allowed_stores=[inputs.stack, (NO_VALUE_FLAG, NO_VALUE_FLAG + 4)])
            assert not result.get("error") and not result.get("failure"), result
            return result["return_value"] & 0xFFFFFFFF

        for setting, rows in tables().items():
            for key, row in enumerate(rows):
                number = row[3]
                # Stored value to choice key, then key to number.
                assert call(setting, row[0], 1, 0) == key, (hex(setting), key)
                assert call(setting, key, 0, 4) == number & 0xFFFFFFFF, (hex(setting), key)
                checked += 2
    assert checked == 2 * sum(len(rows) for rows in tables().values())
