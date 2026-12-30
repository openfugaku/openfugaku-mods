"""The XP5 stock-diagnostics part's located facts, read from each selected body's stock image bytes
and from the loader sources.

The page allocator's cell, pool, page size and limit are read from the allocator's own code, and
its count is shown to only grow: the allocator is the one store to the cell in the kernel. The
task record's stack size and the kernel's stack fill are read from the kernel's thread create,
which also writes the bounds the tasks part reads. The loader's status and the loader window's
end are structural facts of the SD card loader and the target. A body that selects the part adds
its row to BODIES."""

import json
import re
from pathlib import Path

import pytest

from decomp.tools import mod
from tools.bringup.locators.firmware_image import FirmwareImage

ROOT = Path(__file__).resolve().parents[6]

# Firmware: the kernel's translation-table page allocator, its thread create, and the extent of
# the kernel's code searched for stores to the allocator's count.
BODIES = {
    "xe5-112": {
        "page_allocator": 0x00099a00,
        "thread_create": 0x000852a8,
        "kernel_code": (0x00081000, 0x0009f2c0),
    },
}


class Body:
    def __init__(self, firmware):
        self.firmware = firmware
        self.target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
        self.image = FirmwareImage(firmware)
        self.facts = BODIES[firmware]

    def field(self, name):
        value = self.target[name]
        return value if isinstance(value, int) else int(value, 0)

    def text(self, address, count):
        return [f"{i.mnemonic} {i.op_str}" for i in self.image.instructions(address, 4 * count)]


@pytest.fixture(scope="module", params=[pytest.param(name, marks=pytest.mark.firmware(name)) for name in BODIES])
def body(request):
    return Body(request.param)


def test_the_allocator_counts_new_pages_in_its_cell_up_to_its_limit(body):
    """With its free list empty the allocator reads the 32-bit count, refuses at the limit, hands out
    the page at pool + count * page size and stores the count plus one."""
    count, pool = body.field("stock_page_count"), body.field("stock_page_pool")
    page, limit = body.field("stock_page_bytes"), body.field("stock_page_limit")
    text = body.text(body.facts["page_allocator"], 46)
    empty = text.index(f"adrp x1, #{count & ~0xfff:#x}", 12)
    assert text[empty + 1] == f"ldr w1, [x1, #{count & 0xfff:#x}]"
    assert text[empty + 2] == f"cmp w1, #{limit - 1:#x}" and text[empty + 3].startswith("b.hi ")
    assert text[empty + 4] == f"ubfiz x22, x1, #{page.bit_length() - 1:#x}, #0x20"
    assert text[empty + 5] == f"adrp x3, #{pool:#x}" and text[empty + 6] == "add x3, x3, #0"
    assert text[empty + 7] == "add x22, x22, x3"
    assert text[empty + 8 : empty + 11] == ["add w1, w1, #1", f"adrp x3, #{count & ~0xfff:#x}",
                                            f"str w1, [x3, #{count & 0xfff:#x}]"]
    # The free list is tried first: a freed page is handed out again before a new one.
    assert text[10] == f"ldr x22, [x1, #{count - 0x10 & 0xfff:#x}]" and text[11].startswith("cbz x22, ")


def test_nothing_else_in_the_kernel_stores_to_the_count(body):
    """The count only grows between starts: in the kernel's code there are two stores to the cell
    (an adrp of its page and a store at its offset), the allocator's increment and the zero of the
    start-up routine that then takes the first page for the root table."""
    from capstone import CS_ARCH_ARM64, CS_MODE_ARM, Cs

    count = body.field("stock_page_count")
    first, end = body.facts["kernel_code"]
    decoder = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    decoder.skipdata = True
    pages = {}
    stores = []
    for i in decoder.disasm(body.image.read(first, end - first), first):
        operands = [part.strip() for part in i.op_str.split(",")]
        if i.mnemonic == "adrp":
            pages[operands[0]] = int(operands[1].lstrip("#"), 0)
        elif i.mnemonic.startswith("st") and f"#{count & 0xfff:#x}]" in i.op_str:
            base = re.search(r"\[(x\d+), #", i.op_str).group(1)
            if pages.get(base) == count & ~0xfff:
                stores.append((i.address, i.op_str))
    allocator = body.facts["page_allocator"]
    increment = [address for address, operands in stores if allocator < address < allocator + 0xc0]
    zero = [address for address, operands in stores if operands.startswith("wzr, ")]
    assert len(stores) == 2 and len(increment) == 1 and len(zero) == 1
    start = body.text(zero[0], 8)
    assert start[2] == f"str xzr, [x0, #{count - 0x10 & 0xfff:#x}]"
    assert start[3:7] == ["mov x2, #0", "mov x1, #0", "mov w0, #1", f"bl #{allocator:#x}"]
    assert start[7].startswith("adrp x1, #")


def test_the_mod_region_is_reached_at_the_page_its_offset_in_the_pool_names(body):
    """The count at which the allocator hands out the region's first page (248 on the X-E5 1.12, the
    runtime region at the service callback arena and the load window's first page): the pool starts
    below the region and pages are handed out in ascending order. An SD card bundle sits at the top
    of the window instead (tools/sd_boot/xe5_mod_bundle.py), where the count reaches it later."""
    pool, page, limit = (body.field("stock_page_pool"), body.field("stock_page_bytes"),
                         body.field("stock_page_limit"))
    region = int(body.target["runtime_region"]["address"], 0)
    assert pool <= region < pool + limit * page and (region - pool) % page == 0
    assert (region - pool) // page == 248
    assert (body.field("mod_load_window_first") - pool) // page == 248


def test_the_kernel_fills_a_new_tasks_stack_and_records_its_bounds_and_size(body):
    """The thread create fills the stack (x4, w5 bytes) with the fill byte, clears the record, and
    stores the stack's start at the bounds, its size, and its last byte after the start."""
    bounds, size = body.field("stock_task_stack_bounds"), body.field("stock_task_stack_size")
    fill = body.field("stock_task_stack_fill")
    text = body.text(body.facts["thread_create"], 46)
    assert text[0].startswith("stp x29, x30, [sp, #-")
    assert "mov x20, x4" in text[:16] and "mov w21, w5" in text[:16] and "mov x19, x0" in text[:16]
    fill_call = text.index(f"mov w1, #{fill:#x}")
    assert text[fill_call - 1] == "mov w2, w5" and text[fill_call + 1] == "mov x0, x4"
    memset = text[fill_call + 2]
    assert memset.startswith("bl ")
    assert text[fill_call + 3 : fill_call + 7] == ["mov x2, #0x158", "mov w1, #0", "mov x0, x19", memset]
    assert f"str x20, [x19, #{bounds:#x}]" in text and f"str w21, [x19, #{size:#x}]" in text
    last = text.index("sub w21, w21, #1")
    assert text[last + 1 : last + 3] == ["add x20, x20, x21", f"str x20, [x19, #{bounds + 8:#x}]"]


def test_the_loaders_status_is_the_first_object_of_its_card_bss_page(body):
    """The SD card loader keeps one status (three 32-bit words), its times (four 32-bit words)
    and a workspace in the target's card BSS page, the status first, which a link places at the
    page's start, and the times right behind it (status + 12), where the provider reads them
    (words 3 to 6 of the status pointer)."""
    status = body.field("card_loader_status")
    assert status == int(body.target["card_bss"]["address"], 0)
    loader = (ROOT / "tools/sd_boot/xe5_card_loader/arch/aarch64/loader.c").read_text()
    objects = re.findall(r"^(?:static )?(FM_Xe5\w+) (\w+);$", loader, re.MULTILINE)
    assert objects[0] == ("FM_Xe5Status", "FM_Xe5CardLoader_status")
    assert objects[1] == ("FM_Xe5Times", "FM_Xe5CardLoader_times")
    # The guard over stock's page count (FM_Xe5Bundle_watch) follows at status + 28.
    assert objects[2] == ("FM_Xe5Guard", "FM_Xe5CardLoader_guard")
    header = (mod.MODS / "lib/xe5-card-bundle/include/fm_xe5_card_bundle.h").read_text()
    fields = re.search(r"typedef struct \{([^}]*)\} FM_Xe5Status;", header).group(1)
    assert re.findall(r"(\w+) (\w+);", fields) == [("uint32_t", "attempted"), ("FM_Xe5Step", "step"),
                                                    ("uint32_t", "detail")]
    times = re.search(r"typedef struct \{([^}]*)\} FM_Xe5Times;", header).group(1)
    assert re.findall(r"(\w+) (\w+);", times) == [("uint32_t", "held"), ("uint32_t", "held_tick"),
                                                   ("uint32_t", "open_tick"), ("uint32_t", "read_tick")]
    provider = (ROOT / "decomp/mods/lib/stock-diagnostics/xp5/provider.c").read_text()
    reads = re.findall(r"out->(\w+) = status\[(\d)\];", provider)
    assert reads == [("attempted", "0"), ("step", "1"), ("detail", "2"), ("held", "3"),
                     ("held_tick", "4"), ("open_tick", "5"), ("read_tick", "6")]
    # The guard record's words, read from status + 7 words on: every field of FM_Xe5Guard in its
    # order, 32 bits each, the first seven by the guard reader and the rest by the retreat reader.
    guard = re.search(r"typedef struct \{([^}]*)\} FM_Xe5Guard;", header).group(1)
    declared = re.findall(r"uint32_t ([\w, ]+);", re.sub(r"/\*.*?\*/", "", guard, flags=re.DOTALL))
    fields = [name.strip() for names in declared for name in names.split(",")]
    assert "const volatile unsigned int *guard = status + 7;" in provider
    assert re.findall(r"out->(\w+) = guard\[(\d+)\];", provider) == [
        (name, str(index)) for index, name in enumerate(fields)]
    assert len(fields) == 14


def test_the_load_window_ends_at_the_hook_island(body):
    """The loader accepts images that lie in its window, from mod_load_window_first up to
    mod_load_window_end, the start of the hook island, which is the last four pages of stock's
    page-table pool (images high in the pool are reached late by stock's tables); its window is the
    target's (lib/memory/xp5/load-window, generated from these fields), and the runtime region (the
    default build region, at the USB install's callback arena) starts the window and lies inside it."""
    first, end = body.field("mod_load_window_first"), body.field("mod_load_window_end")
    island = body.target["island"]
    assert end == int(island["address"], 0)
    pool_end = body.field("stock_page_pool") + body.field("stock_page_bytes") * body.field("stock_page_limit")
    assert end + int(island["size"], 0) == pool_end
    loader = (ROOT / "tools/sd_boot/xe5_card_loader/arch/aarch64/loader.c").read_text()
    assert '#include "fm_xp5_load_window.h"' in loader and "&FM_Xp5Load_window" in loader
    region = body.target["runtime_region"]
    assert int(region["address"], 0) == first
    assert first + int(region["size"], 0) < end


def test_the_ui_state_comes_from_the_words_the_settings_and_input_parts_read(body):
    """FM_StockDiagnostics_ui reads the shooting screen's state word that the stock settings part
    asks (16 bits, a place of stock's state table; its fact test reads the table from the image)
    and the UI loop's wait mark that the input part tests (a byte; its fact test reads it from the
    UI loop's code), at the same addresses and with the same widths."""
    ours = json.loads((ROOT / "decomp/mods/lib/stock-diagnostics/xp5/lib.json").read_text())["target_fields"]
    settings = json.loads((ROOT / "decomp/mods/lib/stock-settings/xp5/menu-values/lib.json").read_text())
    inputs = json.loads((ROOT / "decomp/mods/lib/input/xp5/lib.json").read_text())["target_fields"]
    assert "stock_setting_screen_state" in ours and "stock_setting_screen_state" in settings["target_fields"]
    assert "ui_loop_waiting" in ours and "ui_loop_waiting" in inputs
    provider = (ROOT / "decomp/mods/lib/stock-diagnostics/xp5/provider.c").read_text()
    assert ("*(const volatile unsigned short *)(address_t)STOCK_DIAGNOSTICS_XP5_STOCK_SETTING_SCREEN_STATE"
            in provider)
    assert "*(const volatile unsigned char *)(address_t)STOCK_DIAGNOSTICS_XP5_UI_LOOP_WAITING" in provider
    settings_code = (ROOT / "decomp/mods/lib/stock-settings/xp5/menu-values/settings.c").read_text()
    assert "*(const volatile uint16_t *)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_SCREEN_STATE" in settings_code
    receive = (ROOT / "decomp/mods/lib/input/xp5/arch/aarch64/receive.c").read_text()
    assert "*(const volatile uint8_t *)(uintptr_t)INPUT_XP5_UI_LOOP_WAITING" in receive
    assert body.field("stock_setting_screen_state") % 2 == 0
