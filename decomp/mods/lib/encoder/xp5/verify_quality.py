"""Run the linked XP5 JPEG selector and the still-only gain hooks.

Use a four-mod emulator profile with jpeg-max, noise-reduction, surround-view
and framing-guideline. The selector and size lookup execute from the mapped
firmware. Initialized limits are synthetic. Group 1, task identity and
configuration reads are explicit substitutions.
"""

import argparse
import json
import struct
from itertools import product
from pathlib import Path
from typing import NamedTuple

from elftools.elf.elffile import ELFFile
from fujimod.emulator.aarch64_harness import (
    Aarch64DriverHarness,
    Aarch64Image,
    Aarch64Inputs,
)

from tools.bringup.locators.firmware_image import FirmwareImage


class Selector(NamedTuple):
    unit: str
    code: int
    end: int
    guard: int
    fine: int
    slot: int
    # L 3:2 size, for a target file without still_sizes.
    size: tuple[int, int] | None = None
    # (kind, FINE row) pairs the still encoder passes, besides kind 0.
    other_kinds: tuple[tuple[int, int], ...] = ()


# Mapped ranges and initial limits for the first L 3:2 job.
SELECTORS = {
    "x100vi-131": Selector(
        "stream-01a202bc", 0x635C60C, 0x635DA00, 0x59A1E19, 0x59A2C00 + 5 * 80 + 20, 1
    ),
    "xe5-112": Selector(
        "stream-01b002bc", 0x69F460C, 0x69F5A00, 0x5F92011, 0x5F92378 + 20, 1
    ),
    "xh2s-730": Selector(
        "stream-00f20274",
        0x5874418,
        0x5876A00,
        0x4F1AFA1,
        0x4F1BE38 + 5 * 60,
        0,
        (6240, 4160),
        ((1, 0x4F1BE38 + 5 * 60), (3, 0x4F1D098 + 5 * 60)),
    ),
    "xt5-431": Selector(
        "stream-00f20274", 0x569E418, 0x56A0A00, 0x4D9C7F1, 0x4D9D688 + 5 * 60, 0
    ),
    "xs20-330": Selector(
        "stream-00f40274", 0x56DE418, 0x56E0A00, 0x4DD07F9, 0x4DD1690 + 5 * 60, 0
    ),
}


def word(value):
    return struct.pack("<I", value)


def verify(build: Path):
    manifest = json.loads((build / "manifest.json").read_text())
    # Bodies without an emulator-mode region (X-S20) check their image build.
    assert manifest["mode"] in ("emulator", "image")
    target = manifest["target"]
    selector = SELECTORS[target]
    root = Path(__file__).resolve().parents[3]
    width, height = (
        selector.size
        or json.loads((root / "targets" / f"{target}.json").read_text())["still_sizes"][:2]
    )
    stock = FirmwareImage(target, unit=selector.unit)
    data = (build / "region.bin").read_bytes()
    base = int(manifest["region"]["address"], 0)
    with (build / "mods.elf").open("rb") as stream:
        elf = ELFFile(stream)
        writable = elf.get_section_by_name(".data")["sh_addr"]
        symbols = {
            s.name: s["st_value"]
            for s in elf.get_section_by_name(".symtab").iter_symbols()
        }
    for site in manifest["words"]:
        if site.get("kind", "bl") != "bl":
            continue                    # an image's overrides and instruction words
        address = int(site["address"], 0)
        assert stock.read(address, 4) == word(int(site["old"], 0))
        instruction = int(site["new"], 0)
        assert instruction >> 26 == 0x25
        assert (
            address + 4 * ((instruction & 0x1FFFFFF) - (instruction & 0x2000000))
            == symbols[site["name"]]
        )
    hooked = {item["name"] for item in manifest["words"]}
    # The NR half runs when noise-reduction is linked: a body without a development provider has none.
    gains = "develop" in hooked
    assert "select_profile" in hooked and (not gains or "read_gain" in hooked)

    images = [
        Aarch64Image("mod", base, data[: writable - base]),
        Aarch64Image(
            "selector",
            selector.code,
            stock.read(selector.code, selector.end - selector.code),
        ),
    ]
    for name, length in (
        ("tx_thread_identify", 4),
        ("cfg_read", 4),
        ("still_nr_group1", 4),
        ("still_nr_normal_keys", 36),
    ):
        if name not in symbols:
            assert not gains, name
            continue
        address = symbols[name]
        images.append(Aarch64Image(name, address, stock.read(address, length)))
    inputs = Aarch64Inputs(
        tuple(images),
        stack=(0x800000, 0x820000),
        stack_pointer=0x81F000,
        return_address=0x830000,
        scratch=(0x840000, 0x850000),
    )
    ram = selector.guard & ~0xFFF
    rows = bytearray(0x4000)
    rows[selector.guard - ram] = 1
    stores = [inputs.stack, inputs.scratch, (writable, base + len(data))]
    capacities = (1000000, 500000)
    if target == "xe5-112":
        # At 0x069f4b20 the stock selector recomputes capacity even
        # for an initialized row. Permit only these two capacity words.
        rows[0x32], rows[0x34] = 45, 30
        capacities = tuple(7728 * 5152 * factor // 80 for factor in (45, 30))
        for pointer_offset in (16, 36):
            start = selector.fine + pointer_offset
            stores.append((start, start + 4))
    fine = struct.pack("<5I", 31, 35, 41, 47, capacities[0])
    normal = struct.pack("<5I", 80, 81, 82, 83, capacities[1])
    tables = ((0, selector.fine), *selector.other_kinds)
    for _, row in tables:
        rows[row - ram : row - ram + 40] = fine + normal
    fixtures = [(writable, data[writable - base :]), (ram, bytes(rows))]
    with Aarch64DriverHarness(inputs, ram_fixture=fixtures) as run:
        put = run.board.write_memory

        def call(name, *args):
            result = run.call(
                symbols[name], args=args, allowed_stores=stores, max_instructions=30000
            )
            assert result["returned"] and not result["failure"], result["failure"]
            return result["return_value"]

        def pointer(address):
            return int.from_bytes(run.read(address, 8), "little")

        limits, state, output = (run.alloc(8) for _ in range(3))
        put(inputs.stack_pointer, struct.pack("<Q", output))
        for enabled in (1, 0):
            put(symbols["FM_JpegMax_ultrafine"], word(enabled))
            for (kind, row), delta in product(tables, (0, 1)):
                for address in (limits, state, output):
                    put(address, bytes(8))
                assert (
                    call(
                        "select_profile",
                        kind,
                        width,
                        height,
                        1,
                        selector.slot + delta,
                        0,
                        limits,
                        state,
                    )
                    == 0
                )
                assert pointer(state) and pointer(output)
                expected = row + 20 * delta
                if enabled and not delta:
                    assert pointer(limits) != expected
                    assert run.read(pointer(limits), 20) == word(16) + fine[4:]
                else:
                    assert pointer(limits) == expected
                assert run.read(row, 40) == fine + normal

        if not gains:
            print(target, "FINE and NORMAL with ULTRAFINE on and off passed")
            return
        task = 1234
        owner = symbols["owner"]
        selected = symbols["selected_gain"]
        keys = struct.unpack("<9I", run.read(symbols["still_nr_normal_keys"], 36))
        observations = []

        def observe(context):
            # Pass the two provider variables as opaque context and output
            # pointers so the stub can inspect the lease before return.
            observations.append((context.u32(owner), context.u32(selected)))
            return 73

        run.stub(symbols["cfg_read"], returns=64, label="unchanged gain")
        run.stub(symbols["tx_thread_identify"], returns=task, label="still task")
        run.stub(
            symbols["still_nr_group1"],
            returns=observe,
            label="inspect lease",
            reads=((0, 4), (1, 4)),
        )
        for level, gain in enumerate((None, 8, 4, 0)):
            put(symbols["FM_NoiseReduction_extension"], word(level))
            assert call("develop", owner, selected) == 73
            assert pointer(owner) == 0 and call("read_gain", keys[0]) == 64
            active, observed = observations.pop()
            if gain is None:
                assert active == 0
                continue
            assert (active, observed) == (task, gain)
            # Replay the captured lease with the same task and a different task.
            for holder in (task, task + 1):
                put(owner, struct.pack("<Q", holder))
                assert all(
                    call("read_gain", key) == (gain if holder == task else 64)
                    for key in keys
                )
                assert call("read_gain", keys[-1] + 1) == 64
            put(owner, bytes(8))
        print(target, "FINE, NORMAL, OFF and nine keys at three NR gains passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, nargs="+")
    for path in parser.parse_args().build:
        verify(path)
