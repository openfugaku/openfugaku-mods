"""RAW CROP FILE's trigger on the X-S10 3.11: the declared naming facts against the firmware image.

The target (decomp/mods/targets/xs10-311.json) declares still_save_name_build and text_append_counted. The X-T20 port
hooks the builder's call that appends the file extension; on the X-S10 that call is at +0x50c.
The checks read the image through the firmware registry and fail if the declaration
or the firmware drifts."""
import json
from pathlib import Path
import struct

import pytest

MODS = Path(__file__).resolve().parents[2]
from decomp.mods.lib.films.xt3 import curve_registry  # noqa: E402

FIRMWARE = 'xs10-311'
SYMBOLS = json.loads((MODS / f'targets/{FIRMWARE}.json').read_text())['symbols']
BUILD = int(SYMBOLS['still_save_name_build'], 16)
APPEND = int(SYMBOLS['text_append_counted'], 16)
EXTENSION_CALL = 0x50c
EXTENSIONS = {0x0265afc8: b'.JPG\0', 0x0265afc0: b'.RAF\0', 0x026898dc: b'.TIF\0'}


@pytest.fixture(scope='module')
def read():
    try:
        return curve_registry.firmware_reader(FIRMWARE)
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def word(read, address):
    return struct.unpack('<I', read(address, 4))[0]


def bl_target(site, instruction):
    assert instruction >> 24 == 0xeb, hex(instruction)
    offset = instruction & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return site + 8 + 4 * offset


def test_append_is_the_counted_strncat(read):
    assert [word(read, APPEND + 4 * i) for i in range(4)] == [0xe52db004, 0xe28db000, 0xe5d03000, 0xe3530000]


def test_builder_appends_the_extension_at_its_hook_site(read):
    assert [word(read, BUILD + 4 * i) for i in range(3)] == [0xe92d4ff0, 0xe28db020, 0xe24dd0e4]
    site = BUILD + EXTENSION_CALL
    assert word(read, site) == 0xebc1d29d
    assert bl_target(site, word(read, site)) == APPEND


def test_extension_strings(read):
    for address, text in EXTENSIONS.items():
        assert read(address, len(text)) == text
