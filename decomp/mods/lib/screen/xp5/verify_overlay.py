"""Exercise a linked XP5 emulator profile on encoded and linear planes.

Use --all to build and check surround-view and framing-guideline on every
configured XP5 target. For existing builds select them in that order. Add aspect-ratio
and digital-focal-length together to check automatic framing. The final stock
installer is the only stub. No boot, camera display or timing is modeled.
"""

import argparse
import hashlib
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

WIDTH, HEIGHT, STRIDE = 960, 640, 3840


TARGETS = Path(__file__).resolve().parents[3] / "targets"


def word(value):
    return struct.pack("<I", value)


def destination(site, key):
    instruction = int(site[key], 0)
    assert instruction >> 26 == 0x25
    return int(site["address"], 0) + 4 * (
        (instruction & 0x1FFFFFF) - (instruction & 0x2000000)
    )


def decode(lengths, rows):
    alpha = bytearray()
    for y, (length,) in enumerate(struct.iter_unpack("<H", lengths)):
        assert length <= STRIDE and length % 5 == 0
        start = y * STRIDE
        if length:
            for opacity, count in struct.iter_unpack(
                "<B3xB", rows[start : start + length]
            ):
                alpha.extend(bytes([opacity]) * (count + 1))
        else:
            alpha.extend(bytes(WIDTH))
        assert len(alpha) == (y + 1) * WIDTH
    return alpha


def verify(build: Path):
    manifest = json.loads((build / "manifest.json").read_text())
    assert manifest["mode"] == "emulator"
    stock = FirmwareImage(manifest["target"])
    target = json.loads((TARGETS / f"{manifest['target']}.json").read_text())
    alpha_byte = 0 if target["osd_linear_abgr"] else 3
    (site,) = (word for word in manifest["words"] if word["mod"] == "lib-screen/xp5")
    assert stock.read(int(site["address"], 0), 4) == word(int(site["old"], 0))
    base = int(manifest["region"]["address"], 0)
    data = (build / "region.bin").read_bytes()
    with (build / "mods.elf").open("rb") as stream:
        elf = ELFFile(stream)
        writable = elf.get_section_by_name(".data")["sh_addr"]
        symbols = {
            s.name: s["st_value"]
            for s in elf.get_section_by_name(".symtab").iter_symbols()
        }
    installer, hook = destination(site, "old"), destination(site, "new")
    pinned = {row["name"]: int(row["address"], 0) for row in manifest["stock_symbols"]}
    assert installer == symbols["osd_install_plane"] == pinned[site["semantic_site"]["callee"]]
    assert symbols["osd_convert_install"] == pinned[site["semantic_site"]["caller"]]
    assert site["semantic_site"]["count"] == 1
    assert hook == symbols[site["name"]]
    inputs = Aarch64Inputs(
        (
            Aarch64Image("mods", base, data[: writable - base]),
            Aarch64Image("installer", installer, stock.read(installer, 4)),
        ),
        stack=(0x800000, 0x801000),
        stack_pointer=0x800FF0,
        return_address=0x810000,
        scratch=(0x820000, 0x830000),
    )
    size, lengths, rows = 0x10000000, 0x10001000, 0x10002000
    args = (7, size, rows, lengths, 0, 13)
    blank = bytes((HEIGHT + 1) * STRIDE)
    empty = bytes(2 * HEIGHT)
    mode, menu = symbols["osd_ui_mode"], symbols["osd_menu_active"]
    fixtures = [
        (writable, data[writable - base :]),
        (mode, word(3)),
        (menu, word(0)),
        (size, struct.pack("<HH", WIDTH, HEIGHT)),
        (lengths, empty),
        (rows, blank),
    ]
    stores = [
        inputs.stack,
        (writable, base + len(data)),
        (lengths, lengths + len(empty)),
        (rows, rows + len(blank)),
    ]
    calls = []

    def observe(context):
        calls.append(tuple(context.arg(i) for i in range(6)))
        return 42

    def publication(width, height, primary=rows):
        stride = width * 4
        return struct.pack("<8sHHIIQI", b"X6OSD\0\1\0", width, height, stride, stride * height, primary, 0)

    with Aarch64DriverHarness(inputs, ram_fixture=fixtures) as run:
        run.stub(installer, returns=observe, label="observe final plane install")
        put = run.board.write_memory

        def present():
            result = run.call(
                hook, args=args, allowed_stores=stores, max_instructions=20_000_000
            )
            assert result["returned"] and not result["failure"], result["failure"]
            assert result["return_value"] == 42 and calls == [args]
            calls.clear()
            return run.read(lengths, len(empty)), run.read(rows, len(blank))

        for active_mode, menu_open in ((4, 0), (3, 1)):
            put(mode, word(active_mode))
            put(menu, word(menu_open))
            assert present() == (empty, blank)
        put(menu, word(0))
        header = b"X6OSD\0\1\0" + empty[8:]
        put(lengths, header)
        assert present() == (header, blank)

        # 65:24 at 1.25x leaves a centered 768 x 284 picture.
        put(symbols["FM_Surround_aspect"], word(2))
        put(symbols["FM_Surround_zoom"], word(1))
        # Compare every guide with a line surround and all three surrounds
        # with the first guide. The profile IDs and menu indices differ.
        samples = {}
        choices = [(1, style) for style in range(3)] + [(guide, 2) for guide in range(2, 7)]
        for guide, style in choices:
            put(symbols["FM_FramingGuide_choice"], word(guide))
            put(symbols["FM_Surround_style"], word(style))
            put(lengths, empty)
            put(rows, blank)
            alpha = decode(*present())
            assert alpha.count(208) > 0
            if style < 2:
                opacity = (255, 128)[style]
                assert alpha.count(opacity) == WIDTH * HEIGHT - 768 * 284
                assert alpha[0] == opacity and alpha[320 * WIDTH + 480] == 0
            else:
                # Dynamic symmetry has diagonals through all four corners.
                assert alpha[0] == (208 if guide == 6 else 0)
                assert alpha[320 * WIDTH + 96] == 208
            # The same roles and colors must survive a change of transport.
            header = publication(WIDTH, HEIGHT + 1) + empty[32:]
            put(lengths, header)
            put(rows, blank)
            metadata, linear = present()
            assert metadata == header and linear[-STRIDE:] == blank[-STRIDE:]
            assert linear[alpha_byte : HEIGHT * STRIDE : 4] == alpha
            samples[guide, style] = hashlib.sha256(alpha).hexdigest()
            print(manifest["target"], guide, style, samples[guide, style], flush=True)
        assert len(set(samples.values())) == len(choices)

        # A valid header for a different buffer, pitch or height must fail
        # before the first paint. The current explicit preview would paint.
        put(rows, blank)
        for bad in (publication(WIDTH, HEIGHT + 1, rows + 4),
                    publication(WIDTH - 1, HEIGHT + 1), publication(WIDTH, HEIGHT)):
            put(lengths, bad)
            assert present() == (bad + empty[32:], blank)

        # X100VI 1.31 LCD descriptor 0x01cbe5b0. The converted surface
        # has twelve extra pixels on each line and one extra scanline.
        width, height, pitch = 900, 600, 912
        put(size, struct.pack("<HH", width, height))
        header = publication(pitch, height + 1) + empty[32:]
        put(lengths, header)
        put(symbols["FM_Surround_aspect"], word(13))
        put(symbols["FM_Surround_zoom"], word(5))
        put(symbols["FM_FramingGuide_choice"], word(0))
        put(symbols["FM_Surround_style"], word(0))
        assert present() == (header, blank)
        if "FM_Aspect_saved" not in symbols:
            return samples

        put(symbols["FM_Aspect_saved"], word(2))
        put(symbols["FM_DigitalCrop_choice"], word(4))
        stock_pixel = bytes.fromhex("80706020")
        put(rows, stock_pixel)
        metadata, pixels = present()
        assert metadata == header and pixels[:4] == stock_pixel
        # 65:24 at 2x. Check every row, including the untouched padding.
        black = bytes.fromhex("000000ff")
        for y in range(height):
            visible = black * width
            if 217 <= y < 383:
                visible = black * 226 + bytes(448 * 4) + black * 226
            if y == 0:
                visible = stock_pixel + visible[4:]
            begin = y * pitch * 4
            assert pixels[begin : begin + pitch * 4] == visible + bytes((pitch - width) * 4), y
        assert not any(pixels[height * pitch * 4 :])

        # Padded hardware RLE surface (900 visible pixels, 912 encoded pixels per row).
        transparent_912 = b"\x00\x00\x00\x00\xff" * 3 + b"\x00\x00\x00\x00\x8f"
        row0_stock = (
            bytes([0x20, 0x80, 0x70, 0x60, 0x00])
            + b"\x00\x00\x00\x00\xff" * 3
            + b"\x00\x00\x00\x00\x8e"
        )
        rle_lengths = struct.pack("<H", 25) + struct.pack("<H", 20) * (height - 1)
        put(lengths, rle_lengths)
        put(rows, b"".join((row0_stock.ljust(pitch * 4, b"\x00") if y == 0 else transparent_912.ljust(pitch * 4, b"\x00")) for y in range(height)))
        out_lengths, out_rows = present()
        for y, (row_len,) in enumerate(struct.iter_unpack("<H", out_lengths)):
            assert 0 < row_len <= pitch * 4 and row_len % 5 == 0
            start = y * pitch * 4
            row_alpha = bytearray()
            for opacity, count in struct.iter_unpack("<B3xB", out_rows[start : start + row_len]):
                row_alpha.extend(bytes([opacity]) * (count + 1))
            assert len(row_alpha) == pitch, (y, len(row_alpha))
            expected_visible = bytearray([255] * width)
            if 217 <= y < 383:
                expected_visible[226 : 226 + 448] = bytes(448)
            if y == 0:
                expected_visible[0] = 0x20
            assert row_alpha[:width] == expected_visible, y
            assert not any(row_alpha[width:]), y
        return samples


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--all", action="store_true", help="build and check every XP5 mod target")
    parser.add_argument("build", type=Path, nargs="*")
    args = parser.parse_args()
    if args.all == bool(args.build):
        parser.error("choose --all or one or more emulator build paths")
    if args.all:
        from decomp.tools import aarch64_api, mod_ninja

        reference = None
        for name in aarch64_api.targets():
            request = mod_ninja.Request(("surround-view", "framing-guideline"), mode="emulator",
                                        target=name, require_all=True)
            samples = verify(mod_ninja.build(request))
            if reference is None:
                reference = samples
            assert samples == reference, f"{name} produced different XP5 guide or surround pixels"
    else:
        for path in args.build:
            verify(path)
