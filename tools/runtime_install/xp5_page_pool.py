"""Locate the XP5 kernel translation-table pool and audit proposed RAM windows.

Run with one or more firmware IDs. The allocator can grow into this space.
Neither a window inside the pool nor one outside it establishes ownership.
"""
import argparse
from dataclasses import dataclass
from hashlib import sha256
import json

from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM

from tools import firmware_registry as registry
from tools.bringup.locators.firmware_image import FirmwareImage


@dataclass(frozen=True)
class PagePool:
    allocator: int
    digest: str
    base: int
    counter: int
    page_size: int = 4096
    pages: int = 1024

    @property
    def end(self):
        return self.base + self.pages * self.page_size

    def first_page(self, address, size):
        """First page the kernel would have to leave unused for this window."""
        if size <= 0 or address % self.page_size or not self.base <= address < address + size <= self.end:
            raise ValueError("window must start on a page and fit inside the kernel pool")
        return (address - self.base) // self.page_size


def candidates(image):
    # On a free-list miss, compare the page index to 1023, branch out
    # on overflow, then zero-extend the index and shift it by 12 bits.
    for match in image.patterns(bytes.fromhex("3ffc0f71e8feff54367c74d3")):
        entry = match - 0x8c
        try:
            code = image.read(entry, 0xb4)
        except ValueError:
            continue
        if (code[0xa0:0xa8].hex() != "d602038b21040011"  # add base and increment index
                or code[0xb0:].hex() != "e2ffff17"        # branch to common fill path
                or code[0x80:0x84].hex() != "c0035fd6"):
            continue
        # Resolve all three ADRP pairs. The load and the store must use
        # the same 32-bit counter. The page base is a direct address.
        read, load, base, add, write, store = (
            word for offset in (0x84, 0x98, 0xa8) for word in image.words(entry + offset, 2)
        )
        if (read & 0x9f00001f != 0x90000001 or load & 0xffc003ff != 0xb9400021
                or base & 0x9f00001f != 0x90000003 or add != 0x91000063
                or write & 0x9f00001f != 0x90000003 or store & 0xffc003ff != 0xb9000061):
            continue

        def page(offset):
            instruction, = image.instructions(entry + offset, 4)
            return instruction.operands[1].imm

        counter = page(0x84) + ((load >> 10) & 4095) * 4
        if counter != page(0xa8) + ((store >> 10) & 4095) * 4:
            continue
        pool = PagePool(entry, sha256(code).hexdigest(), page(0x98), counter)
        if 0 < counter < pool.base and pool.end <= 1 << 32:
            yield pool


def free_list_cell(image, pool):
    """The cell the allocator pops a freed table page from before it takes a new one."""
    page, load, test = image.words(pool.allocator + 0x24, 3)
    # adrp x1, PAGE; ldr x22, [x1, #offset]; cbz x22, miss
    if page & 0x9f00001f != 0x90000001 or load & 0xffc003ff != 0xf9400036 or test & 0xff00001f != 0xb4000016:
        raise ValueError('The page allocator does not start with the free-list read')
    instruction, = image.instructions(pool.allocator + 0x24, 4)
    return instruction.operands[1].imm + ((load >> 10) & 4095) * 8


def locate(image):
    if image.arch != "aarch64":
        raise ValueError("expected AArch64 firmware")
    pools = list(candidates(image))
    if len(pools) != 1:
        raise ValueError(f"expected one mapped kernel allocator, found {len(pools)}")
    return pools[0]


class LoaderImage(FirmwareImage):
    """Inspect the qualified loader input without starting another unpack graph."""

    def __init__(self, address, data):
        self.arch = "aarch64"
        self.aliases = (0,)
        self.regions = [(address, data)]
        self.decoder = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
        self.decoder.detail = True


def check_target(pool, target):
    for field, value in (("stock_page_pool", pool.base), ("stock_page_count", pool.counter),
                         ("stock_page_bytes", pool.page_size), ("stock_page_limit", pool.pages)):
        if field in target and registry.number(target[field]) != value:
            raise ValueError(f"{target['firmware']} {field} differs from stock {value:#x}")


def audit(firmware):
    pool = locate(FirmwareImage(firmware))
    path = registry.ROOT / "decomp/mods/targets" / f"{firmware}.json"
    target = json.loads(path.read_text()) if path.exists() else {}
    check_target(pool, target)
    result = dict(allocator=hex(pool.allocator), sha256=pool.digest, counter=hex(pool.counter),
                  start=hex(pool.base), end=hex(pool.end), pages=pool.pages)
    for name in ("region", "runtime_region", "island"):
        if name in target:
            area = target[name]
            start, size = registry.number(area["address"]), registry.number(area["size"])
            if start < pool.end and start + size > pool.base and size:
                result[name] = dict(first_page=pool.first_page(start, size), size=size)
    if "mod_load_window_first" in target:
        first = registry.number(target["mod_load_window_first"])
        size = registry.number(target["mod_load_window_end"]) - first
        result["mod_load_window"] = dict(first_page=pool.first_page(first, size), size=size)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", nargs="+")
    for name in parser.parse_args().firmware:
        print(name, json.dumps(audit(name)))
