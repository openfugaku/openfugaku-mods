"""Recover the XP5 still record pool and cache helper from registered stock code.

Run with one or more firmware IDs. A pool match alone does not establish
the encoder ABI, the active image dimensions or the second slot offset.
"""

import argparse
import hashlib
import json
import struct
from dataclasses import asdict, dataclass
from pathlib import Path

from tools.bringup.locators.firmware_image import FirmwareImage


@dataclass(frozen=True)
class RecordPool:
    table_entry: int
    reference: int
    start: int
    end: int
    pitch: int
    rows: int


def record_pools(image):
    # Two adjacent 48-byte recr entries. The first is an untyped byte
    # pool, the second specifies the footprint of one pitched input.
    for marker in image.patterns(struct.pack("<4I", 0, 0, 0, 1)):
        address = marker - 32
        if address % 8:
            continue
        try:
            raw = image.read(address, 96)
        except ValueError:
            continue
        bank, start, second, size = struct.unpack_from("<4Q", raw)
        if bank > 3 or second or not start or start % 4096 or start + size > 1 << 32:
            continue
        length, pitch, width, rows, kind = struct.unpack_from("<Q4I", raw, 72)
        if kind != 2 or not rows or not pitch or pitch != width or pitch * rows != length:
            continue
        if size != ((2 * length + 4095) & ~4095):
            continue
        references = list(image.patterns(struct.pack("<QQ", 1, address)))
        if len(references) != 1 or references[0] % 8:
            continue
        yield RecordPool(address, references[0], start, start + size, pitch, rows)


def jpeg_layout(image, pool):
    # The record directory uses 24-byte (count, pointer, tags) entries.
    # The raw byte pool anchors the directory, but the primary allocation
    # 25 entries earlier can point to entirely different addresses.
    count, pointer, _ = struct.unpack("<3Q", image.read(pool.reference - 25 * 24, 24))
    if not pointer or pointer % 8 or count not in (1, 2, 3, 4):
        raise ValueError("invalid primary allocation directory")

    def allocation(index):
        data = image.read(pointer + index * 48, 48)
        bank, start, plane, length, pitch, width, rows, kind = struct.unpack("<4Q4I", data)
        if (bank > 3 or plane or not start or start % 4096 or start + length > 1 << 32
                or pitch != pool.pitch or width != pitch or not 0 < rows <= pool.rows):
            raise ValueError("invalid primary allocation geometry")
        return bank, start, length, rows, kind

    bank, start, length, rows, kind = allocation(0)
    if kind == 1 and count in (3, 4):
        # An arena can extend past the byte pool. Keep the narrow bound.
        # Its internal split still needs a separately checked target fact.
        if start != pool.start or start + length < pool.end or rows != pool.rows:
            raise ValueError("primary arena does not cover the record pool")
        return {"remap_window_start": start, "remap_window_end": pool.end}
    if kind != 2 or count not in (1, 2) or length != rows * pool.pitch:
        raise ValueError("invalid pitched primary allocation")
    if count == 1:
        # A split at the exclusive end leaves an empty second slot.
        # No partial page may be remapped past the allocation.
        end = (start + length) & ~4095
        if end == start:
            raise ValueError("primary allocation has no complete page")
        return {"remap_window_start": start, "second_buffer_start": end,
                "remap_window_end": end}
    other_bank, second, size, height, other_kind = allocation(1)
    if (second < start + length or (other_bank, size, height, other_kind)
            != (bank, length, rows, kind)):
        raise ValueError("inconsistent pitched primary allocations")
    return {"remap_window_start": start, "second_buffer_start": second,
            "remap_window_end": second + size}


def cache_helpers(image):
    # recChangeMemProtectType(mode, address, size). Pin the prologue,
    # argument shuffle, mode -> flags selection, return and error paths.
    # Check relocated BLs and the diagnostic reference separately.
    labels = set(image.strings("recChangeMemProtectType"))
    for address in image.patterns(bytes.fromhex("fd7bbea9fd030091e303002a")):
        try:
            code = image.read(address, 84)
        except ValueError:
            continue
        if hashlib.sha256(code[:40]).hexdigest() != "73e92914f71df99f4bb37f365974a308064f8087cabc8c08788aa92930aa7d00":
            continue
        if hashlib.sha256(code[44:68] + code[80:]).hexdigest() != "2528251d3478957228f607bcea7203f53d9079c9af9102430f4f23787d49e30b":
            continue
        if any(struct.unpack_from("<I", code, i)[0] >> 26 != 0x25 for i in (40, 76)):
            continue
        if any(item["register"] == "x0" and item["value"] in labels
               for item in image.constants(address + 68, 8)):
            yield address


def locate(image):
    if image.arch != "aarch64":
        raise ValueError("expected AArch64 firmware")
    helpers, pools = list(cache_helpers(image)), list(record_pools(image))
    if len(helpers) != 1 or len(pools) != 1:
        raise ValueError(f"expected one cache helper and record pool, found {helpers!r}, {pools!r}")
    pool = pools[0]
    return {"plane_remap": helpers[0], **jpeg_layout(image, pool)}, pool


def check_target(firmware):
    facts, pool = locate(FirmwareImage(firmware))
    path = Path(__file__).resolve().parents[3] / "targets" / f"{firmware}.json"
    if path.exists():
        target = json.loads(path.read_text())
        if "plane_remap" in target:
            for key, value in facts.items():
                if int(target[key], 0) != value:
                    raise ValueError(f"{firmware} {key} differs from stock {value:#x}")
            split = int(target["second_buffer_start"], 0)
            limit = int(target["max_buffer_bytes"], 0)
            left = split - facts["remap_window_start"]
            right = facts["remap_window_end"] - split
            if facts.get("second_buffer_start") == facts["remap_window_end"]:
                right = left
            if split % 4096 or not 0 < limit <= min(left, right, pool.pitch * pool.rows):
                raise ValueError(f"{firmware} invalid slot bounds")
    return {key: hex(value) for key, value in (facts | asdict(pool)).items()}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", nargs="+")
    for name in parser.parse_args().firmware:
        print(name, check_target(name))
