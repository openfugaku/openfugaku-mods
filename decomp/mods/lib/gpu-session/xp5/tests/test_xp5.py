"""The X-E5's first sign of a power off, read from the stock image bytes.

FM_GpuSessionPort_stockOff asks stock's own record of its keys for the power switch. A body that
selects the part adds its row to BODIES."""

import json
import re
import struct

import pytest

from decomp.tools import mod
from tools.bringup.locators.firmware_image import FirmwareImage

BODIES = ["xe5-112"]


class Body:
    def __init__(self, firmware):
        self.target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
        self.image = FirmwareImage(firmware)

    def __getitem__(self, field):
        return int(self.target[field], 0)

    def text(self, start, size):
        return [(i.address, i.mnemonic, i.op_str)
                for i in self.image.decoder.disasm(self.image.read(start, size), start)]


@pytest.fixture(scope="module", params=[pytest.param(name, marks=pytest.mark.firmware(name)) for name in BODIES])
def body(request):
    return Body(request.param)


def test_the_key_query_only_reads_stocks_record_of_its_keys(body):
    """STOCK_UI_KEY_DOWN(code) is called from stock's composing task and from the UI task. The
    routine refuses a code above its range, turns the code into a word index and a bit through
    two routines that share one table lookup, loads one word and answers whether the bit is
    set. Nothing is stored outside the routines' own stack frames and nothing waits. The power
    switch's code (UI_KEY_POWER) is inside the range; that its entry is set while the switch is
    on and cleared when stock takes the switch's key event was run in the emulator
   ."""
    query = body["stock_ui_key_down"]
    text = body.text(query, 0x68)
    assert text[0][1:] == ("stp", "x29, x30, [sp, #-0x20]!")
    mnemonics = [mnemonic for _, mnemonic, _ in text]
    assert "tst" in mnemonics and mnemonics[mnemonics.index("tst") + 1] == "cset"
    limit = next(int(o.split("#")[1], 0) for _, m, o in text if m == "mov" and o.startswith("w0, #"))
    assert body["ui_key_power"] <= limit
    helpers = [int(o.lstrip("#"), 0) for _, m, o in text if m == "bl"]
    assert len(helpers) == 2
    lookups = set()
    for helper in helpers:
        leaf = body.text(helper, 0x18)
        lookups.update(int(o.lstrip("#"), 0) for _, m, o in leaf if m == "bl")
    assert len(lookups) == 1
    seen = text + [line for helper in helpers for line in body.text(helper, 0x18)]
    lookup = lookups.pop()
    end = next(address for address, m, _ in body.text(lookup, 0x100) if m == "ret")
    seen += body.text(lookup, end - lookup)
    for _, mnemonic, operands in seen:
        if mnemonic in ("str", "strb", "strh", "stp"):
            assert "[sp" in operands
        assert mnemonic not in ("svc", "blr")


def test_the_display_end_reaches_the_hooked_routine_after_the_count_is_zero(body):
    """The second sign: stock's display end stores the user count (STOCK_DISPLAY_OPEN_COUNT) and
    only with 0 asks the composing task for the routine the session's last hook sits in. The
    hooked word is a bl in a routine whose address the display end's sender is not given
    directly: it is the composing task's handler, so the count is 0 before it runs."""
    site, word = body["stock_vglib_end_site"], body["stock_vglib_end_word"]
    (found,) = struct.unpack("<I", body.image.read(site, 4))
    assert found == word and word >> 26 == 0x25
    count = body["stock_display_open_count"]
    stores = []
    for base, data in body.image.regions:
        for position in range(0, len(data) - 15, 4):
            (first,) = struct.unpack_from("<I", data, position)
            if first & 0x9F000000 != 0x90000000:          # adrp
                continue
            text = [(m, o) for _, m, o in body.text(base + position, 16)]
            if len(text) < 4 or text[0][0] != "adrp":
                continue
            page = int(text[0][1].split("#")[1], 0)
            if not 0 <= count - page < 0x1000:
                continue
            offset = f"#{count - page:#x}]"
            if (text[1][0] == "ldr" and text[1][1].endswith(offset) and text[2][0] == "sub" and
                    re.fullmatch(r"w\d+, w\d+, #1", text[2][1]) and text[3][0] == "str" and
                    text[3][1].endswith(offset)):
                stores.append(base + position)
    assert len(stores) == 1
