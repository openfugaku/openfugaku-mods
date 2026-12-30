"""The X-S20 3.30 text-ID window above the stock bound, checked on the stock code.

Stock draw code treats a UILIB ID above 0x1448 as no text. The target's bound sites
(`uilib_text_bound_sites`) are the `mov xN, #0x1448` words of the comparisons on the menu
list and choice caption path; `uilib-text-window/window.c` rewrites their immediate to the last
reserved ID. Here the stock bytes of the UI runtime segment are read, each site is proven to
be that MOVZ, and the stock classifiers run in the AArch64 driver harness with the words
patched the same way (declared harness patches, recorded in every result) for an ID inside
the window. The leaf getter `uilib_text_utf16` is a declared callee stub: the `xp5-text`
hook answers it on the camera and the library's own host test covers that table.
Not a camera run and not a full boot: the placement of the draw on the menu path is static."""

import json
import struct

import pytest
from capstone import CS_ARCH_ARM64, CS_MODE_ARM, Cs

from decomp.tools import mod
from fujimod.emulator.aarch64_harness import Aarch64DriverHarness, Aarch64Image, Aarch64Inputs
from tools.bringup.locators.firmware_image import FirmwareImage

pytestmark = pytest.mark.firmware("xs20-330")

UNIT = "stream-00f40274"
KIND = 0x0528746C         # 1: dynamic text, 0: unknown ID
LINES = 0x0528C450        # line count of an ID, 0xff: unknown ID
LINE_INFO = 0x0528C258    # 1 for an ID the draw takes as text
POINTER = 0x05287510      # caption pointer getter
LEAF_UTF16 = 0x0528C54C
MOVZ_X = 0xD2800000
IMMEDIATE = 0x1FFFE0
STUB_POINTER = 0x00BD0000
CODE = (0x04EA4000, 0x0528D000)  # the stream from its start to the leaf getters


@pytest.fixture(scope="module")
def target():
    return json.loads((mod.MODS / "targets/xs20-330.json").read_text())


@pytest.fixture(scope="module")
def image():
    return FirmwareImage("xs20-330", unit=UNIT)


def number(value):
    return int(value, 0) if isinstance(value, str) else value


def sites(target):
    return [number(site) for site in target["uilib_text_bound_sites"]]


def test_every_bound_site_is_the_stock_movz_of_the_stock_bound(target, image):
    stock = number(target["uilib_text_stock_last"])
    assert len(set(sites(target))) == len(sites(target)) == 13
    for site in sites(target):
        (word,) = struct.unpack("<I", image.read(site, 4))
        assert word & ~0x1F == MOVZ_X | stock << 5, hex(site)


def test_every_bound_site_feeds_a_compare_with_its_own_register(target, image):
    """One site at a time: the loaded bound is used by a compare within the next words, so
    rewriting that site's immediate changes exactly one stock comparison."""
    decoder = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    for site in sites(target):
        load, *following = decoder.disasm(image.read(site, 32), site)
        register = load.op_str.split(",")[0]
        use = next((word for word in following
                    if register in [operand.strip() for operand in word.op_str.split(",")]), None)
        assert use is not None and use.mnemonic in ("cmp", "ccmp"), (hex(site), use and use.mnemonic)


def test_the_window_lies_above_the_stock_bound_and_the_marker_id(target):
    first, last = number(target["uilib_text_first"]), number(target["uilib_text_last"])
    stock = number(target["uilib_text_stock_last"])
    assert stock + 1 < first <= last <= 0xFFFF


def widened(target, image):
    last = number(target["uilib_text_last"])
    patches = []
    for site in sites(target):
        (word,) = struct.unpack("<I", image.read(site, 4))
        patches.append((site, struct.pack("<I", word & ~IMMEDIATE | last << 5)))
    return patches


def run(target, image, patches, identifier):
    code = Aarch64Image("ui", CODE[0], image.read(CODE[0], CODE[1] - CODE[0]))
    inputs = Aarch64Inputs((code,), stack=(0x380000, 0x390000), stack_pointer=0x38F000,
                           return_address=0x3A0000, scratch=(0x3B0000, 0x3C0000))
    results = {}
    with Aarch64DriverHarness(inputs, ram_fixture=[], patches=patches) as harness:
        harness.stub(LEAF_UTF16, returns=STUB_POINTER, label="uilib_text_utf16")
        for name, entry in (("kind", KIND), ("lines", LINES), ("line_info", LINE_INFO), ("pointer", POINTER)):
            result = harness.call(entry, args=(identifier, 0), max_instructions=2000,
                                  allowed_stores=[inputs.stack])
            assert not result.get("error") and not result.get("failure"), (name, result)
            results[name] = result["return_value"] & 0xFFFFFFFFFFFFFFFF
        results["patched_words"] = len(result["patches"])
    return results


def test_stock_refuses_an_id_in_the_window_and_the_patched_sites_take_it_as_text(target, image):
    identifier = number(target["uilib_text_first"]) + 3
    stock = run(target, image, [], identifier)
    assert (stock["kind"] & 0xFF, stock["lines"] & 0xFF, stock["line_info"] & 0xFF, stock["pointer"]) \
        == (0, 0xFF, 0, 0)
    patched = run(target, image, widened(target, image), identifier)
    assert (patched["kind"] & 0xFF, patched["lines"] & 0xFF, patched["line_info"] & 0xFF, patched["pointer"]) \
        == (1, 1, 1, STUB_POINTER)
    assert patched["patched_words"] == len(sites(target))


def answers(target, image, patches, identifier):
    result = run(target, image, patches, identifier)
    del result["patched_words"]
    return result


def test_ids_above_the_window_and_the_stock_families_keep_their_answers(target, image):
    last = number(target["uilib_text_last"])
    stock_last = number(target["uilib_text_stock_last"])
    patches = widened(target, image)
    for identifier in (last + 2, 0x7FFFFFFF, 0xFC000000):
        assert answers(target, image, patches, identifier) == answers(target, image, [], identifier), hex(identifier)
    # The stock dynamic ID keeps being text.
    assert answers(target, image, patches, stock_last) == answers(target, image, [], stock_last)
    # The line-info check admits one ID above its bound (`sub x2, x0, #1`), as stock does for 0x1449;
    # only that classifier answers, the kind, line count and pointer stay refusals.
    assert answers(target, image, [], stock_last + 1)["line_info"] & 0xFF == 1
    above = answers(target, image, patches, last + 1)
    assert (above["line_info"] & 0xFF, above["kind"] & 0xFF, above["pointer"]) == (1, 0, 0)
