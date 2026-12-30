"""Run the stock setter and the stock main-settings save over the spare setting IDs.

ui_setting_set_current_profile_value(id, value, image 0) reads the saved main
image (0x7ad4 bytes at backup offset 8) into the settings store, applies the
write and, when the value changed, copies the store back into the saved RAM
image. fuji_native_settings_save then builds the 32 KiB journal record (main
image at record +0x104) and hands it to rotating_store_append, the flash
journal. A spare ID is flash-backed when its value reaches that record.

Stubs (each in the result): fuji_current_task (returns a task), the
fc_graphics lock pair, rotating_store_append and the record cache update
0x01498000."""

import struct

import pytest

from fujimod.emulator.aarch64_harness import Aarch64DriverHarness, Aarch64Image, Aarch64Inputs
from tools.bringup.locators.firmware_image import FirmwareImage

# Per firmware: setter, save, store, saved RAM image, journal record buffer,
# stubs, and per spare ID the store offset and width (None: the stock writer
# does not store the ID).
BODIES = {
    "xs20-330": dict(
        setter=0x012AC23C, save=0x0149A224, store=0x025AF9D0, saved=0x02508480, record=0x021B2850,
        code=(0x01101000, 0x01500000), data=((0x01760000, 0x01770000), (0x01AD0000, 0x01AD4000)),
        ram=((0x02036000, 0x0203E000), (0x021B0000, 0x021C8000), (0x024EC000, 0x024F8000),
             (0x02508000, 0x02512000), (0x025AC000, 0x025C8000), (0x025E8000, 0x025F0000),
             (0x02620000, 0x02634000)),
        stubs={0x014C593C: ("fuji_current_task", 1), 0x014C616C: ("fc_graphics_lock", 0),
               0x014C61CC: ("fc_graphics_unlock", 0), 0x0149867C: ("rotating_store_append", 0),
               0x01498000: ("settings record cache update", 0)},
        append=0x0149867C, lock=0x014C616C,
        spare={0xDF2: (0x6844, 4), 0xDF1: (0x6840, 4), 0xDF3: (0x68F9, 1), 0xDEF: (0x6838, 4),
               0xDF0: (0x683C, 4), 0xDD9: (0x01CC, 4),
               0xDE3: None, 0xDEA: None, 0xDEB: None, 0xDD8: None}),
}
CASES = [(firmware, setting) for firmware, body in BODIES.items() for setting in body["spare"]]
VALUE = 0x5A5A1234


@pytest.mark.parametrize("firmware,setting", [
    pytest.param(firmware, setting, marks=pytest.mark.firmware(firmware), id=f"{firmware}-{setting:#x}")
    for firmware, setting in CASES])
def test_spare_setting_reaches_the_flash_journal_record(firmware, setting):
    body = BODIES[firmware]
    image = FirmwareImage(firmware)
    start, end = body["code"]
    images = (Aarch64Image("code", start, image.read(start, end - start)),) + tuple(
        Aarch64Image(f"data{a:x}", a, image.read(a, b - a), executable=False) for a, b in body["data"])
    inputs = Aarch64Inputs(images, stack=(0x380000, 0x390000), stack_pointer=0x38F000,
                           return_address=0x3A0000, scratch=(0x3B0000, 0x3C0000))
    ram = list(body["ram"])
    stores = [inputs.stack, inputs.scratch] + ram
    with Aarch64DriverHarness(inputs, ram_fixture=[(a, bytes(b - a)) for a, b in ram]) as run:
        for address, (label, value) in body["stubs"].items():
            run.stub(address, returns=value, label=label)

        def call(entry, *args):
            result = run.call(entry, args=args, max_instructions=1_000_000, allowed_stores=stores)
            assert result["returned"] and not result.get("failure"), result.get("failure")
            return result

        set_hits = call(body["setter"], setting, VALUE, 0)["stub_hits"]
        # The lock is taken once to read the saved image and once more to
        # write it back; a write that stores nothing skips the write back.
        locks = sum(hit["address"] == body["lock"] for hit in set_hits)
        layout = body["spare"][setting]
        saved = run.read(body["saved"] + 8, 0x7AD4)
        if layout is None:
            assert locks == 1
            assert saved == bytes(len(saved))
        else:
            assert locks == 2
            offset, size = layout
            expected = VALUE.to_bytes(4, "little")[:size]
            assert run.read(body["store"] + offset, size) == expected
            assert saved[offset - 8:offset - 8 + size] == expected
        hits = call(body["save"])["stub_hits"]
        assert [hit["arguments"][2] for hit in hits if hit["address"] == body["append"]] == [body["record"]]
        if layout is not None:
            assert run.read(body["record"] + 0x104 + offset - 8, size) == expected
