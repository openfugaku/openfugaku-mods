"""Check linked XP5 crop hooks with a synthetic stock descriptor.

Supply a runtime build with ASPECT RATIO 65:24 and DIGITAL CROP 2.00x.
The primary address for descriptor crops deliberately has no backing memory.
Add WHITE THIN and 2.00X desqueeze together to exercise a separate writable
S input with modeled page translations. Preview and Exif buffers are writable.
See each firmware’s xcape-ports.md for the stock locations and limits.
"""

import argparse
import json
import struct
from pathlib import Path

from elftools.elf.elffile import ELFFile
from fujimod.emulator.aarch64_harness import (
    Aarch64DriverHarness,
    Aarch64Image,
    Aarch64Inputs,
)

from tools.bringup.locators.firmware_image import FirmwareImage
from decomp.mods.lib.picture_shape.xp5.locate import locate


def call_sites(stock, caller, callee):
    start, stop = caller
    return tuple(pc for pc in range(start, stop, 4)
                 if stock.read(pc, 4) == word(0x94000000 | (((callee - pc) // 4) & 0x3FFFFFF)))


def word(value):
    return struct.pack("<I", value)


def descriptor(address, width, height, pitch, capacity=None):
    return struct.pack(
        "<8xQQI4xIIII", address, 0, capacity or height * pitch, pitch, width * 2, height, 0x03100402
    )


def header(width, height, equivalent):
    # Little-endian TIFF. IFD0 has only the Exif directory pointer.
    tiff = b"II*\0" + word(8) + struct.pack("<HHHIIIH", 1, 0x8769, 4, 1, 26, 0, 3)
    for tag, kind, value in ((0xA002, 4, width), (0xA003, 4, height), (0xA405, 3, equivalent)):
        tiff += struct.pack("<HHII", tag, kind, 1, value)
    app = b"Exif\0\0" + tiff + word(0)
    return b"\xff\xd8\xff\xe1" + struct.pack(">H", len(app) + 2) + app


def verify(build: Path):
    manifest = json.loads((build / "manifest.json").read_text())
    firmware = manifest["target"]
    assert manifest["mode"] == "runtime"
    root = Path(__file__).resolve().parents[3]
    target = json.loads((root / "targets" / f"{firmware}.json").read_text())
    stock = FirmwareImage(firmware, unit=target["stock_overlays"][0])
    facts, pool = locate(stock)
    remap = facts["plane_remap"]
    ledger = root.parent / "firmwares" / firmware / "symbols.tsv"
    functions = {}
    for line in ledger.read_text().splitlines():
        fields = line.split("\t")
        if len(fields) >= 3 and fields[2] in ("still_compress", "still_exif_head"):
            functions[fields[2]] = int(fields[0], 0), int(fields[1], 0)
    data = (build / "region.bin").read_bytes()
    base = int(manifest["region"]["address"], 0)
    with (build / "mods.elf").open("rb") as stream:
        elf = ELFFile(stream)
        writable = elf.get_section_by_name(".data")["sh_addr"]
        entries = list(elf.get_section_by_name(".symtab").iter_symbols())
        symbols = {s.name: s["st_value"] for s in entries}
        # Static functions in unrelated translation units can share a name.
        functions_by_address = {(s.name, s["st_value"]) for s in entries if s["st_info"]["type"] == "STT_FUNC"}
    images = [Aarch64Image("mods", base, data[: writable - base])]
    for name in (
        "tx_thread_identify",
        "malloc",
        "free",
        "still_jpeg_encode_start",
        "still_exif_build",
        "jpeg_profile_select",
    ):
        address = symbols[name]
        images.append(Aarch64Image(name, address, stock.read(address, 4)))

    images.append(Aarch64Image("stock_remap", remap, stock.read(remap, 4)))
    encode_site, = call_sites(stock, functions["still_compress"], symbols["still_jpeg_encode_start"])
    exif_sites = call_sites(stock, functions["still_exif_head"], symbols["still_exif_build"])
    assert len(exif_sites) == 4
    hooks = {}
    for site in manifest["words"]:
        pc = int(site["address"], 0)
        assert stock.read(pc, 4) == word(int(site["old"], 0))
        if site["name"] in ("encode", "write_exif"):
            assert site["name"] == ("encode" if pc == encode_site else "write_exif")
            instruction = int(site["new"], 0)
            assert instruction >> 26 == 0x25
            destination = pc + 4 * ((instruction & 0x1FFFFFF) - (instruction & 0x2000000))
            assert (site["name"], destination) in functions_by_address
            assert site["mod"] == ("lib-still-passes" if pc == encode_site else "lib-picture-shape/xp5")
            hooks[pc] = destination
    assert set(hooks) == {encode_site, *exif_sites}

    inputs = Aarch64Inputs(
        tuple(images),
        stack=(0x380000, 0x390000),
        stack_pointer=0x38F000,
        return_address=0x3A0000,
        scratch=(0x3B0000, 0x3C0000),
    )
    shot = 0x8000000
    param, desc, output, exif = (shot + offset for offset in (0x5000, 0x5100, 0x5200, 0x5400))
    preview, heap = shot + 0x10000, shot + 0x110000
    for field, value in facts.items():
        assert int(target[field], 0) == value, field
    primary, stride = facts["remap_window_start"], pool.pitch
    original = descriptor(primary, 7728, 5152, stride)
    fixtures = [(writable, data[writable - base :]), (shot, bytes(0x220000))]
    transforms = "FM_Matte_choice" in symbols and "FM_DesqueezeJpeg_choice" in symbols
    pixels, pitch_s = int(target["second_buffer_start"], 0), 7808
    pair = b"\x4f\x4f\x80\x80"
    capacity = 2592 * pitch_s
    stores = [inputs.stack, (writable, base + len(data)), (shot, shot + 0x220000)]
    if transforms:
        fixtures.append((pixels, pair * (capacity // 4)))
        stores.append((pixels, pixels + capacity))
    with Aarch64DriverHarness(inputs, ram_fixture=fixtures) as run:
        put = run.board.write_memory
        observed, allocations, pages = [], [], []
        attribute = 0x44
        remaps = []
        fail_remap = False

        def change_cache(context):
            nonlocal attribute
            mode, address, length = (context.arg(i) for i in range(3))
            assert (address, length) == (pixels, capacity)
            remaps.append(mode)
            attribute = 0xFF if mode else 0x44
            return int(mode and fail_remap)

        bad_page = None
        deny_heap = False

        def translate(context):
            page = context.arg(0)
            pages.append(page)
            if page == bad_page:
                return rejection
            return (attribute << 56) | page

        if transforms:
            run.stub(remap, returns=change_cache, label="stock record pool cache switch")
            run.stub(symbols["FM_LateHook_translate"], returns=translate, label="synthetic writable NC pages")
            matte, squeeze = symbols["FM_Matte_choice"], symbols["FM_DesqueezeJpeg_choice"]
            assert run.read(matte, 4) == word(1) and run.read(squeeze, 4) == word(6)
            put(matte, word(0))
            put(squeeze, word(0))

        def allocate(context):
            assert 0 < context.arg(0) <= 655360 and not allocations
            if deny_heap:
                return 0
            allocations.append(heap)
            return heap

        def release(context):
            assert context.arg(0) == allocations.pop()
            return 0

        def observe(context):
            address = context.arg(2)
            # Use the opaque last argument to observe the lease in the stub's snapshot.
            assert tuple(context.arg(i) for i in (0, 1, 3, 4, 5)) == (
                shot,
                param,
                0x42,
                0,
                symbols["window_owner"],
            )
            observed.append((address, context.read(address, 48), context.u32(context.arg(5))))
            if address == desc and context.read(desc + 8, 8) == struct.pack("<Q", preview):
                assert context.read(preview, 4) != pair
                if transforms and pages:
                    assert context.read(preview + 60 * pitch + 44 * 2, 4) == bytes([255, 255, 128, 128])
                assert context.read(preview + (height // 2) * pitch + pitch // 2, 4) == pair
            return 57

        run.stub(
            symbols["still_jpeg_encode_start"],
            returns=observe,
            label="stock encoder",
            reads=[(0, 0xB0000), (2, 48), (5, 8)],
        )
        for name, result in (
            ("FM_StillXP5Ticks", 1),
            ("FM_StillXP5Frequency", 1_000_000_000),
            ("tx_thread_identify", 0x1234),
            ("malloc", allocate),
            ("free", release),
            ("still_exif_build", 59),
            ("FM_Caches_transfer", 1),
            ("FM_Caches_transferEnclosing", 1),
        ):
            if name.startswith("FM_Caches_") and name not in symbols:
                continue  # not linked: no site calls it
            run.stub(symbols[name], returns=result, label=name)

        def call(site, args, expected):
            result = run.call(
                hooks[site],
                args=args,
                max_instructions=80_000_000,
                allowed_stores=stores,
                system_values=(("DAIF", 0),),
            )
            assert result["returned"] and result["return_value"] == expected and not result["failure"], (
                result["return_value"],
                result["failure"],
                result["instructions"],
            )

        def encode():
            call(encode_site, (shot, param, desc, 0x42, 0, symbols["window_owner"]), 57)
            assert run.read(symbols["window_owner"], 8) == bytes(8) and not allocations
            return observed.pop()

        aspect, zoom = symbols["FM_Aspect_saved"], symbols["FM_DigitalCrop_choice"]
        assert run.read(aspect, 4) == word(2) and run.read(zoom, 4) == word(4)
        put(desc, original)
        put(shot + int(target["shot_primary_plane"], 0), original)
        for ratio, factor, x, y, w, h in (
            (2, 4, 1920, 1860, 3888, 1432),
            (7, 4, 1920, 1280, 3888, 2592),
            # All eleven presets in menu order. Unzoomed 3:2 passes
            # through the original descriptor, checked separately below.
            (1, 0, 0, 1212, 7728, 2728),
            (2, 0, 0, 1148, 7728, 2856),
            (3, 0, 0, 960, 7728, 3232),
            (4, 0, 0, 932, 7728, 3288),
            (5, 0, 0, 488, 7728, 4176),
            (6, 0, 0, 404, 7728, 4344),
            (8, 0, 448, 12, 6832, 5128),  # 5124 rounds up to the next eight-row boundary
            (9, 0, 704, 48, 6320, 5056),
            (10, 0, 896, 32, 5936, 5088),
            (11, 0, 1344, 56, 5040, 5040),
        ):
            put(aspect, word(ratio))
            put(zoom, word(factor))
            address, view, owner = encode()
            offset = y * stride + 2 * x
            assert address != desc and owner == 0x1234 and run.read(desc, 48) == original
            assert view == descriptor(primary + offset, w, h, stride, 5152 * stride - offset)
        put(zoom, word(0))
        put(aspect, word(7))
        assert encode() == (desc, original, 0)
        put(aspect, word(2))
        for width, height, pitch, rows in ((5472, 3648, 11008, 2024), (3888, 2592, 7808, 1432)):
            parent = descriptor(primary, width, height, pitch)
            put(desc, parent)
            address, view, owner = encode()
            offset = (height - rows) // 2 * pitch
            assert address != desc and owner == 0x1234 and run.read(desc, 48) == parent
            assert view == descriptor(primary + offset, width, rows, pitch, pitch * height - offset)
        wide = descriptor(primary, 3888, 2184, 7808)
        put(desc, wide)
        assert encode() == (desc, wide, 0)
        put(desc, original)
        put(zoom, word(4))
        for address in (shot + int(target["heif_output_offset"], 0), param + 4, desc + 8, desc + 16):
            put(address, word(1))
            assert encode() == (desc, run.read(desc, 48), 0)
            put(address, word(0))
            put(desc, original)

        for index, width, height in ((1, 160, 120), (2, 640, 480)):
            pitch = width * 2
            buf = pair * (height * pitch // 4)
            put(preview, buf)
            put(param, word(index))
            put(desc, descriptor(preview, width, height, pitch))
            assert encode() == (desc, run.read(desc, 48), 0)
            assert run.read(preview, len(buf)) == buf

        put(param, word(0))
        before = header(7728, 5152, 27)
        put(output, struct.pack("<8xQ8xI", exif, len(before)))
        for selector in (0, 1):
            put(shot + int(target["shot_plane_selector"], 0), word(selector))
            put(shot + int(target["shot_primary_plane"], 0), bytes(48) if selector else original)
            put(shot + int(target["shot_alternate_plane"], 0), original if selector else bytes(48))
            for site in exif_sites:
                put(exif, before)
                call(site, (shot, param, output, 0), 59)
                assert run.read(exif, len(before)) == header(3888, 1432, 54)

        assert not pages
        if not transforms:
            return
        small = descriptor(pixels, 3888, 2592, pitch_s)
        put(desc, small)
        put(shot + int(target["shot_plane_selector"], 0), word(0))
        put(shot + int(target["shot_primary_plane"], 0), small)
        put(matte, word(1))
        put(squeeze, word(6))
        expected_pages = list(range(pixels, pixels + capacity, 4096))
        bad_page = expected_pages[-1]
        status = shot + 0x5700

        def withheld():
            put(status, word(0))
            call(encode_site, (shot, param, desc, 0x42, status, symbols["window_owner"]), 1)
            assert run.read(status, 4) == word(1) and not observed and not allocations
            assert run.read(symbols["window_owner"], 8) == bytes(8)

        for rejection in (1, (0xFF << 56) | bad_page, (0x44 << 56) | (bad_page + 4096)):
            pages.clear()
            withheld()
            assert pages == expected_pages and not remaps
        bad_page = None
        fail_remap = True
        withheld()
        assert remaps == [1, 0] and attribute == 0x44
        fail_remap = False
        deny_heap = True
        withheld()
        deny_heap = False
        assert run.read(pixels, capacity) == pair * (capacity // 4)

        # The 65:24 and 2.00x profile also applies to stock previews.
        # For S the picture spans x=38..119 on the 160-pixel canvas.
        # The white inset starts inside the black exterior mask.
        width, height, pitch = 160, 120, 320
        buf = pair * (height * pitch // 4)
        put(preview, buf)
        put(param, word(1))
        put(desc, descriptor(preview, width, height, pitch))
        assert encode() == (desc, run.read(desc, 48), 0)
        assert run.read(preview, len(buf)) == buf
        put(param, word(0))
        put(desc, small)

        # Give the first pair a different luma on the first source row.
        # At 728 -> 368 the two Q8 weights are 129 and 127.
        put(matte, word(0))
        offset = 932 * pitch_s + 960 * 2
        put(pixels + offset, bytes([0, 0, 128, 128]))
        address, view, owner = encode()
        assert address != desc and owner == 0x1234
        assert view == descriptor(pixels + offset, 1968, 368, pitch_s, capacity - offset)
        assert run.read(pixels + offset - 4, 12) == pair + bytes([39, 39, 128, 128]) + pair
        assert run.read(pixels + offset + 1968 * 2, 4) == pair
        put(pixels + offset, pair)
        put(matte, word(1))

        # Keep the in-place matte and row reduction below the checked
        # harness's store limit using a synthetic 8.20:1 CUSTOM entry.
        put(symbols["ratios"] + 12 * 4, struct.pack("<HH", 820, 100))
        put(aspect, word(12))
        pages.clear()
        remaps.clear()
        address, view, owner = encode()
        assert pages == expected_pages * 3 and remaps == [1, 0] and attribute == 0x44
        assert address != desc and owner == 0x1234 and run.read(desc, 48) == small
        offset = 1176 * pitch_s + 1408 * 2
        assert view == descriptor(pixels + offset, 1072, 120, pitch_s, capacity - offset)
        white = b"\xff\xff\x80\x80"
        for y in range(120):
            row = pixels + offset + pitch_s * y
            assert run.read(row - 4, 8) == pair + white
            assert run.read(row + 2140, 8) == white + pair
            assert run.read(row + 1072, 4) == (pair if 31 <= y < 89 else white)
        put(exif, header(3888, 2592, 27))
        call(exif_sites[0], (shot, param, output, 0), 59)
        assert run.read(exif, len(before)) == header(1072, 120, 54)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    verify(parser.parse_args().build)
