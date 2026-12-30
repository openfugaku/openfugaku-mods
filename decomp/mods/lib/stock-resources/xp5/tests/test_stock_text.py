"""The stock facts of the XP5 text provider, read from each selected body's stock image.

Stock's UI library answers a line of a text as UTF-16 and the number of lines a text has. Both
routines begin by holding the text's number, less one, against the last number the library has,
and the line count of a text of the main table is the signed byte at offset 2 of its 16-byte
descriptor. The checks here hold the target fields to that code. The library is an overlay stock
loads after start, so the routines are read from its own unit. What they answer at run time is
shown by the probe's emulator run, not here. A body
that selects the part adds its row to BODIES."""

import json

import pytest

from decomp.tools import mod
from tools.bringup.locators.firmware_image import FirmwareImage

# Firmware: the unit of the image that holds stock's UI library.
BODIES = {"xe5-112": "stream-01b002bc"}


class Body:
    def __init__(self, firmware):
        self.firmware = firmware
        self.target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
        self.image = FirmwareImage(firmware, unit=BODIES[firmware])

    def field(self, name):
        return int(self.target[name], 0)

    def text(self, address, size):
        return [f"{instruction.mnemonic} {instruction.op_str}".strip()
                for instruction in self.image.instructions(address, size)]


@pytest.fixture(scope="module", params=[pytest.param(name, marks=pytest.mark.firmware(name)) for name in BODIES])
def body(request):
    return Body(request.param)


def holds_the_number_against_the_last(body, lines):
    last = f"#{body.field('uilib_text_last'):#x}"
    less_one = lines.index("sub x2, x0, #1")
    limit = next(at for at, line in enumerate(lines) if line.startswith("mov x") and line.endswith(last))
    register = lines[limit].split()[1].rstrip(",")
    compare = lines.index(f"cmp x2, {register}")
    return less_one < compare and limit < compare and lines[compare + 1].startswith("b.hi")


def test_both_routines_check_the_texts_number(body):
    assert holds_the_number_against_the_last(body, body.text(body.field("uilib_text_utf16"), 0x20))
    assert holds_the_number_against_the_last(body, body.text(body.field("uilib_text_lines"), 0x14))


def test_the_line_count_is_the_descriptors_signed_byte(body):
    lines = body.text(body.field("uilib_text_lines"), 0x40)
    end = lines.index("ret")
    assert "ldrsb w0, [x1, #2]" in lines[:end]
    assert any(line.startswith("add x1, x0, x1, lsl #4") for line in lines[:end])
