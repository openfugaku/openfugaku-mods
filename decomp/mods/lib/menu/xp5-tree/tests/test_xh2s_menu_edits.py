"""X-H2S 7.30 menu row-order edits, shadow copies and in place, on stock code.

Both proof mods are built through the Ninja graph and installed into the
AArch64 routine harness exactly as their manifests say: region bytes at the
mod region and hook words patched into the stock image. Stock routines then
run over the cursor block: the row builder 0x2d1d1c4 and the node move
0x2d1d5c8 (event 0x16 enters a row, 0x17 goes back). Callees outside the menu
module are explicit stubs.
"""
import json
import struct
from pathlib import Path

import pytest
from elftools.elf.elffile import ELFFile

from decomp.tools import mod_ninja
from fujimod.emulator.aarch64_harness import Aarch64DriverHarness, Aarch64Image, Aarch64Inputs
from tools import firmware_registry as registry
from tools.bringup.locators.firmware_image import FirmwareImage

FIRMWARE = "xh2s-730"
SHADOW = mod_ninja.Request(("menu-edit-shadow-proof",), mode="emulator", target=FIRMWARE)
REMAP = mod_ninja.Request(("menu-edit-remap-proof",), mode="emulator", target=FIRMWARE)
pytestmark = [pytest.mark.ninja_build(SHADOW), pytest.mark.ninja_build(REMAP)]

CURSOR = 0x274A8C8
REGISTRY, REGISTRY_ROWS = 0x1AF6148, 450
LOOKUP = 0x1605078
ROOT, SETUP, POWER = 0x1B89958, 0x1F2B240, 0x1F29BF0
ROW_BUILDER, NODE_MOVE = 0x2D1D1C4, 0x2D1D5C8
ENTER, BACK = 0x16, 0x17
STOCK_KEYS, EDITED_KEYS = [0, 3, 7, 8], [0, 3, 8, 7]
PERFORMANCE_MODE, POWER_OFF_TEMPERATURE = 0x1B9A5C0, 0x1B99050
# The page holding POWER MANAGEMENT's child (0x1f299c0) and record (0x1f29a10)
# tables. The in-place run gets it as RAM with its stock bytes.
TABLE_PAGE = 0x1F29000
TABLES = ((0x1F299C0, 0x50), (0x1F29A10, 4 * 0x60))
# Zeroed stock globals the move path reads.
GLOBAL_PAGES = (0x299C000, 0x29DF000, 0x29D6000, 0x29D4000, 0x2944000)
STUBS = (
    (0x2D1B8B4, "menu value 0x44 (visible rows): the page row count", 4),
    (0x2FB2C94, "row availability (setting, key): available", 0),
    (0x2D1BA10, "menu value lookup", 0),
    (0x1455088, "ui mode", 0),
    (0x2F9E8A4, "menu change notification", 0),
    (0x1454FF8, "menu sound", 0),
    (0x2FC93F0, "row display state", 0),
)


def require_firmware():
    if not FirmwareImage(FIRMWARE).regions:
        pytest.skip("The X-H2S 7.30 update image is unavailable")


class Session:
    def __init__(self, generation: Path, *, writable_tables: bool, missing_key: bool = False):
        self.manifest = json.loads((generation / "manifest.json").read_text())
        region = self.manifest["region"]
        self.symbols = {s["name"]: int(s["address"], 0) for s in self.manifest["symbols"]}
        firmware = FirmwareImage(FIRMWARE)
        images, table_bytes = [], b""
        for base, data in firmware.regions:
            if base < 0x1000000:
                continue
            if writable_tables and base <= TABLE_PAGE < base + len(data):
                cut = TABLE_PAGE - base
                images += [Aarch64Image(f"stock-{base:#x}", base, bytes(data[:cut])),
                           Aarch64Image(f"stock-{TABLE_PAGE + 0x1000:#x}", TABLE_PAGE + 0x1000,
                                        bytes(data[cut + 0x1000:]))]
                table_bytes = bytes(data[cut:cut + 0x1000])
            else:
                images.append(Aarch64Image(f"stock-{base:#x}", base, bytes(data)))
        base, data = int(region["address"], 0), (generation / "region.bin").read_bytes()
        self.region = (base, data)
        # The region's code runs from an image; its data sections are RAM.
        with (generation / "mods.elf").open("rb") as stream:
            elf = ELFFile(stream)
            split = min(s["sh_addr"] for s in elf.iter_sections()
                        if s["sh_flags"] & 3 == 3 and s["sh_size"])
            order_keys, = [s["st_value"] for s in elf.get_section_by_name(".symtab").iter_symbols()
                           if s.name == "order_keys"]
        images.append(Aarch64Image("mod-code", base, data[:split - base]))
        self.inputs = Aarch64Inputs(tuple(images), stack=(0x380000, 0x390000), stack_pointer=0x38F000,
                                    return_address=0x3A0000, scratch=(0x3B0000, 0x3C0000))
        fixture = [(CURSOR & ~0xFFF, bytes(0x3000)), (split, data[split - base:]),
                   *[(page, bytes(0x1000)) for page in GLOBAL_PAGES]]
        if writable_tables:
            fixture.append((TABLE_PAGE, table_bytes))
        patches = []
        for word in self.manifest["words"]:
            patches.append((int(word["address"], 0), struct.pack("<I", int(word["new"], 0))))
        if missing_key:
            # Negative control: the order's last key becomes 9, which the page lacks.
            patches.append((order_keys + 12, struct.pack("<i", 9)))
        self.stores = [self.inputs.stack, (CURSOR & ~0xFFF, (CURSOR & ~0xFFF) + 0x3000),
                       (split, base + len(data))]
        if writable_tables:
            self.stores += [(address, address + size) for address, size in TABLES]
        self.harness = Aarch64DriverHarness(self.inputs, ram_fixture=fixture, patches=patches)
        for target, label, returns in STUBS:
            self.harness.stub(target, returns=returns, label=label)
        if "fm_block_writable" in self.symbols:
            # AT S1E1W is not modeled by the emulator; the camera run checks it.
            self.harness.stub(self.symbols["fm_block_writable"], returns=int(writable_tables),
                              label="AT S1E1W write translation: " + ("writable" if writable_tables else "read-only"))

    def __enter__(self):
        self.harness.__enter__()
        return self

    def __exit__(self, *args):
        self.harness.__exit__(*args)

    def call(self, entry, *args):
        result = self.harness.call(entry, args=args, max_instructions=2_000_000, allowed_stores=self.stores)
        assert not result.get("error") and not result.get("failure"), result
        return result.get("return_value", 0)

    def u64(self, address):
        return struct.unpack("<Q", self.harness.read(address, 8))[0]

    def keys(self, node):
        children, keys = self.u64(node + 0x20), []
        for row in range(65):
            key, _, _ = struct.unpack("<iIQ", self.harness.read(children + 16 * row, 16))
            if key == 0x7FFFFFFE:
                return keys
            keys.append(key)
        raise AssertionError("no end row")

    def set_cursor(self, node, row):
        self.harness.board.write_memory(CURSOR, struct.pack("<Q", node))
        self.harness.board.write_memory(CURSOR + 0xC, struct.pack("<I", row))

    def walk_page(self, page):
        """Build the rows, enter row 2 and go back; return what stock did."""
        self.set_cursor(page, 0)
        self.call(ROW_BUILDER, 0, 0, 0, 0)
        visible = struct.unpack("<I", self.harness.read(CURSOR + 0x1C, 4))[0]
        self.set_cursor(page, 2)
        self.call(NODE_MOVE, 0, ENTER, 0, 0, 0)
        entered = self.u64(CURSOR)
        self.call(NODE_MOVE, 0, BACK, 0, 0, 0)
        return visible, entered, self.u64(CURSOR)


def stock_registry():
    firmware = FirmwareImage(FIRMWARE)
    rows = [struct.unpack("<iIQ", firmware.read(REGISTRY + 16 * i, 16)) for i in range(REGISTRY_ROWS + 1)]
    assert rows[-1][2] == 0 and all(node for _, _, node in rows[:-1])
    return [(key, node) for key, _, node in rows[:-1]]


def test_shadow_copies_reorder_the_page_and_leave_stock_untouched():
    require_firmware()
    generation = mod_ninja.build(SHADOW)
    with Session(generation, writable_tables=False) as s:
        word, = s.manifest["words"]
        assert int(word["address"], 0) == LOOKUP
        copies = {}
        for key, node in stock_registry():
            found = s.call(LOOKUP, key & 0xFFFFFFFF)
            if node in (ROOT, SETUP, POWER):
                assert s.region[0] <= found < s.region[0] + len(s.region[1])
                copies[node] = found
            else:
                assert found == node, (key, hex(node), hex(found))
        assert s.call(LOOKUP, 0x7FFF0000) == 0
        assert set(copies) == {ROOT, SETUP, POWER}
        firmware = FirmwareImage(FIRMWARE)
        for stock, copy in copies.items():
            # Stock fields except the parent and child pointers the copies own.
            assert s.harness.read(copy, 0x18) == firmware.read(stock, 0x18)
            assert s.harness.read(copy + 0x30, 8) == firmware.read(stock + 0x30, 8)
        assert s.u64(copies[SETUP] + 0x18) == copies[ROOT]
        assert s.u64(copies[POWER] + 0x18) == copies[SETUP]
        assert s.keys(POWER) == STOCK_KEYS
        assert s.keys(copies[POWER]) == EDITED_KEYS
        assert s.walk_page(copies[POWER]) == (4, POWER_OFF_TEMPERATURE, copies[POWER])


def test_stock_page_baseline():
    require_firmware()
    generation = mod_ninja.build(REMAP)
    with Session(generation, writable_tables=True) as s:
        assert s.keys(POWER) == STOCK_KEYS
        assert s.walk_page(POWER) == (4, PERFORMANCE_MODE, POWER)


def remap_result(s):
    abi, status, calls, opened = struct.unpack("<4Q", s.harness.read(s.symbols["menu_edit_remap_result"], 32))
    assert abi == 1
    return status, calls, opened


def test_in_place_edit_reorders_and_restores_the_page():
    require_firmware()
    generation = mod_ninja.build(REMAP)
    with Session(generation, writable_tables=True) as s:
        assert s.manifest["words"] == []
        s.call(s.symbols["menu_edit_remap_apply"], 0)
        assert remap_result(s) == (0, 1, 0)
        assert s.keys(POWER) == EDITED_KEYS
        assert s.walk_page(POWER) == (4, POWER_OFF_TEMPERATURE, POWER)
        s.call(s.symbols["menu_edit_remap_apply"], 0)
        assert remap_result(s) == (6, 2, 0)
        s.call(s.symbols["menu_edit_remap_restore"], 0)
        assert remap_result(s) == (5, 3, 0)
        assert s.keys(POWER) == STOCK_KEYS


def test_in_place_edit_refuses_read_only_tables_without_listed_entries():
    require_firmware()
    generation = mod_ninja.build(REMAP)
    with Session(generation, writable_tables=False) as s:
        s.call(s.symbols["menu_edit_remap_apply"], 0)
        assert remap_result(s) == (2, 1, 0)
        assert s.keys(POWER) == STOCK_KEYS


def test_shadow_refuses_an_order_naming_a_missing_key():
    require_firmware()
    generation = mod_ninja.build(SHADOW)
    with Session(generation, writable_tables=False, missing_key=True) as s:
        for node, key in ((ROOT, 0), (SETUP, 119), (POWER, 183)):
            assert s.call(LOOKUP, key) == node
        assert struct.unpack("<i", s.harness.read(s.symbols["menu_edit_shadow_state"], 4))[0] == 3
        assert s.walk_page(POWER) == (4, PERFORMANCE_MODE, POWER)


def test_in_place_edit_refuses_an_order_naming_a_missing_key():
    require_firmware()
    generation = mod_ninja.build(REMAP)
    with Session(generation, writable_tables=True, missing_key=True) as s:
        s.call(s.symbols["menu_edit_remap_apply"], 0)
        assert remap_result(s) == (4, 1, 0)
        assert s.keys(POWER) == STOCK_KEYS
