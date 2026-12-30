"""The stock facts of the XP5 font part, read from each selected body's stock image.

Stock's UI library keeps one font engine: a record whose second word is the font handle, whose
word at 0x110 is the font class of the camera's language, and whose bytes from 0x114 are the
foreground, edge and background colors. Its configure routine takes a 0x34-byte configuration,
refuses a cell outside 1..100, sets the engine's options from it and stores the colors; its text
size routine answers a UTF-16 text's width, height and a third word; its raster routine takes a
request of the buffer's bytes, the buffer and extra columns and rows, and refuses a buffer
smaller than the text's pixels at four bytes each. The checks hold the target fields to that
code. The library is an overlay stock loads after start, so the routines are read from its own
unit. What they draw at run time is shown by the probe's emulator run
, not here. A body that selects the part adds its row."""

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

    def engine(self):
        """The engine record: the font handle is its second word."""
        return self.field("stock_font_handle") - 8


@pytest.fixture(scope="module", params=[pytest.param(name, marks=pytest.mark.firmware(name)) for name in BODIES])
def body(request):
    return Body(request.param)


def page_and_offset(address):
    return f"adrp x0, #{address & ~0xfff:#x}", address & 0xfff


def loads_the_handle(lines, body):
    page, offset = page_and_offset(body.field("stock_font_handle"))
    at = lines.index(page)
    return any(line.startswith("ldr x") and line.endswith(f"[x0, #{offset:#x}]")
               for line in lines[at + 1:at + 3])


def test_configure_checks_the_cell_and_sets_the_options(body):
    lines = body.text(body.field("stock_font_configure"), 0x328)
    assert loads_the_handle(lines[:8], body)
    assert lines.count("cmp w1, #0x63") == 1 and "cmp w4, #0x63" in lines
    keys = [int(line.split("#")[1], 16) for line in lines if line.startswith("mov w1, #")]
    for key in (1, 2, 4, 5, 0x17, 0x18, 0x2f, 0x28, 0x2a, 0x14, 0x15, 3):
        assert key in keys


def test_configure_stores_the_colors_and_reads_the_class(body):
    lines = body.text(body.field("stock_font_configure"), 0x328)
    engine = body.engine()
    assert f"add x21, x21, #{engine & 0xfff:#x}" in lines
    colors = body.field("stock_font_colors") - engine
    class_offset = body.field("stock_font_class") - engine
    assert f"ldr w0, [x21, #{class_offset:#x}]" in lines
    # Plain text: foreground from bytes 0x10, background from 0x14.
    assert f"strb w1, [x21, #{colors:#x}]" in lines
    assert f"strb w1, [x21, #{colors + 8:#x}]" in lines
    assert "ldrb w1, [x19, #0x10]" in lines and "ldrb w1, [x19, #0x14]" in lines
    # Outlined text: its foreground from bytes 0x18.
    assert "ldrb w1, [x19, #0x18]" in lines
    # The last field read is the format at 0x30: the configuration is 0x34 bytes.
    offsets = [int(line.split("#")[1].rstrip("]"), 16) for line in lines
               if line.startswith(("ldr w", "ldrb w")) and "[x19, #" in line]
    assert max(offsets) == 0x30


def test_text_size_answers_three_words(body):
    lines = body.text(body.field("stock_font_text_size"), 0xe0)
    assert loads_the_handle(lines, body)
    stores = [line for line in lines if line.startswith("str w1, [x20") or line.startswith("str w0, [x20")]
    assert stores == ["str w1, [x20]", "str w1, [x20, #4]", "str w0, [x20, #8]"]


def test_raster_checks_the_callers_buffer(body):
    lines = body.text(body.field("stock_font_raster"), 0x110)
    assert any(line.startswith("ldr x23, [x0, #") for line in lines[:8])
    assert "ldr x0, [x20, #8]" in lines and "cbz x0, " in " ".join(lines)
    assert "ldr w0, [x20, #0x10]" in lines and "ldr w2, [x20, #0x14]" in lines
    compare = lines.index("cmp w0, w1, lsl #2")
    assert lines[compare - 1] == "ldr w0, [x20]" and lines[compare + 1].startswith("b.lo")


def test_option_getter_takes_the_object_and_a_key(body):
    lines = body.text(body.field("stock_font_option_get"), 0x40)
    assert lines[0].startswith("cbz x0, ")
    assert "mov w19, w1" in lines and "ldr x0, [x0]" in lines
