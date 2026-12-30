"""lib/resources' portable core on an AArch64 body: pointer-wide ids and pools, executed as guest A64."""

import json
from pathlib import Path

import pytest

from decomp.tools import mod_ninja_aarch64 as aarch64
from tools import checked_inputs, firmware_registry as registry

FIXTURE = Path(__file__).with_name("aarch64-core-fixture")
TARGET = "xh2s-730"


@pytest.fixture(scope="module")
def build(tmp_path_factory):
    firmware = registry.load(TARGET)
    checked_inputs.request_unpacked(firmware)
    generation = aarch64.build(aarch64.Request((str(FIXTURE),), target=TARGET),
                               root=tmp_path_factory.mktemp("resources-aarch64-ninja"))
    return generation, json.loads((generation / "manifest.json").read_text())


def call(build, name):
    from fujimod.emulator.aarch64_harness import Aarch64Image, Aarch64Inputs
    from fujimod.emulator.driver_harness import DriverHarness

    from tools.bringup.locators.firmware_image import FirmwareImage

    from elftools.elf.elffile import ELFFile

    generation, manifest = build
    stock = FirmwareImage(TARGET)
    # Read-only sections are images; writable ones (the pool) are RAM.
    images, ram = [], []
    with (generation / "mods.elf").open("rb") as stream:
        for section in ELFFile(stream).iter_sections():
            if not section["sh_flags"] & 2 or not section["sh_size"]:  # SHF_ALLOC
                continue
            data = bytes(section["sh_size"]) if section["sh_type"] == "SHT_NOBITS" else section.data()
            if section["sh_flags"] & 1:  # SHF_WRITE
                ram.append((section["sh_addr"], data))
            else:
                images.append(Aarch64Image("mods_" + section.name.strip("."), section["sh_addr"], data,
                                           executable=bool(section["sh_flags"] & 4)))
    images += [Aarch64Image(row["name"], int(row["address"], 16),
                            stock.read(int(row["address"], 16), int(row["end"], 16) - int(row["address"], 16)))
               for row in manifest["stock_symbols"]]
    inputs = Aarch64Inputs(images=tuple(images), stack=(0x300000, 0x304000), stack_pointer=0x303000,
                           return_address=0x310000, scratch=(0x320000, 0x330000))
    entry = next(int(s["address"], 16) for s in manifest["symbols"] if s["name"] == name)
    with DriverHarness(inputs, ram_fixture=ram) as harness:
        result = harness.call(entry, max_instructions=20000)
    assert result["failure"] is None and result["returned"], result
    return result["registers"]["x0"] & 0xffffffff


def test_core_builds_without_the_x70_renderer(build):
    _, manifest = build
    sources = {Path(source).name for source in manifest["sources"]}
    assert "resources.c" in sources and "overlay_x70.c" not in sources
    # The pool's prototype copy is the only stock call.
    assert [row["name"] for row in manifest["stock_symbols"]] == ["memcpy"]


def test_a_static_id_names_its_declaration(build):
    assert call(build, "fixture_declared") == 3


def test_shared_resource_bounds_match_the_uncached_shared_vma(build):
    generation, _ = build
    from elftools.elf.elffile import ELFFile

    with (generation / "mods.elf").open("rb") as stream:
        elf = ELFFile(stream)
        shared = elf.get_section_by_name(".x70mod.shared")
        symbols = elf.get_section_by_name(".symtab")
        values = {name: symbols.get_symbol_by_name(name)[0]["st_value"] for name in (
            "__x70mod_shared_start", "__x70mod_shared_end")}
    assert values["__x70mod_shared_start"] == shared["sh_addr"]
    assert values["__x70mod_shared_end"] == shared["sh_addr"] + shared["sh_size"]


def test_pool_ids_are_stable_per_owner_and_index(build):
    assert call(build, "fixture_pool") == 7


def test_invalid_ids_are_refused(build):
    assert call(build, "fixture_rejects") == 0
