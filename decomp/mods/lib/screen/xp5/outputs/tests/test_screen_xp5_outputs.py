"""Check the X-S20 3.30 picture outputs part's route word against the stock image.

The word is the panel field of the LCD controller context (lcdc_context1 + 0xa4). The stock context update
(0x014350b0) reads it at 0x014350e4 and 0x01435128 as a route index; the check below decodes both loads from the
image. The provider's logic is checked on the host in check.c."""
import struct

import pytest

from tools.bringup.locators.firmware_image import FirmwareImage

pytestmark = pytest.mark.firmware("xs20-330")

ROUTE_WORD = 0x0260AB6C
CONTEXT_BASE = 0x026099D8
CONTEXT_OFFSET = 0x1194
READERS = (0x014350E0, 0x01435124)


def test_the_provider_word_is_the_one_stock_reads_as_the_route():
    image = FirmwareImage("xs20-330")
    first = struct.unpack("<II", image.read(READERS[0], 8))
    second = struct.unpack("<II", image.read(READERS[1], 8))
    # add x2,x2,#0x9d8 (after adrp x2,0x2609000), then ldr w0,[x2,#0x1194].
    assert first == (0x91276042, 0xB9519440)
    assert CONTEXT_BASE + CONTEXT_OFFSET == ROUTE_WORD
    # adrp x0,0x260a000, then ldr w0,[x0,#0xb6c].
    assert second == (0xB0008EA0, 0xB94B6C00)
    assert 0x0260A000 + 0xB6C == ROUTE_WORD
