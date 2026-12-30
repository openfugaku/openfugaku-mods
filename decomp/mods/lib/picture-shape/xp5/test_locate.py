"""Check the XP5 record pool relationship without depending on a particular update."""

import struct

import pytest

from decomp.mods.lib.picture_shape.xp5 import locate
from tools.bringup.locators.firmware_image import FirmwareImage


def records(start, pitch, rows, *, extra=0, referenced=True, slots=None):
    size = (pitch * rows * 2 + 4095) & ~4095
    table = struct.pack("<3Q", len(slots) if slots else 3, 26 * 24 + 96, 0) + bytes(24 * 24)
    reference = struct.pack("<3Q", 1, 26 * 24 if referenced else 0, 0)
    pool = struct.pack("<4Q4I", start >> 30, start, 0, size + extra, 0, 0, 0, 1)
    source = struct.pack("<4Q4I", 1, 0x50000000, 0, pitch * rows, pitch, pitch, rows, 2)
    if slots is None:
        primary = struct.pack("<4Q4I", 0, start, 0, size, pitch, pitch, rows, 1)
    else:
        primary = b"".join(struct.pack("<4Q4I", 0, base, 0, pitch * height,
                                       pitch, pitch, height, 2) for base, height in slots)
    return table + reference + pool + source + primary


class Image:
    arch = "aarch64"
    aliases = (0,)
    read = FirmwareImage.read
    patterns = FirmwareImage.patterns

    def __init__(self, data):
        self.regions = [(0, data)]


@pytest.mark.parametrize("start,pitch,rows", [
    (0x285DD000, 15744, 5276), (0x81400000, 12672, 4320), (0x36FB8000, 23616, 8860),
])
def test_pool_uses_the_referenced_pitched_pair(start, pitch, rows):
    pool, = locate.record_pools(Image(records(start, pitch, rows)))
    assert pool.start == start
    assert pool.end == start + ((2 * pitch * rows + 4095) & ~4095)
    assert (pool.pitch, pool.rows) == (pitch, rows)


def test_pool_rejects_wrong_capacity_unaligned_unreferenced_and_overflow():
    for start, options in ((0x285DD000, {"extra": 4096}), (0x285DD001, {}),
                           (0x285DD000, {"referenced": False}), (0xFFFFF000, {})):
        assert not list(locate.record_pools(Image(records(start, 15744, 5276, **options))))


def test_locator_requires_one_pool_and_one_helper(monkeypatch):
    image = Image(records(0x285DD000, 15744, 5276))
    for helpers in ([], [1, 2]):
        monkeypatch.setattr(locate, "cache_helpers", lambda _: helpers)
        with pytest.raises(ValueError, match="expected one"):
            locate.locate(image)
    monkeypatch.setattr(locate, "cache_helpers", lambda _: [1])
    facts, pool = locate.locate(image)
    assert facts == {"plane_remap": 1, "remap_window_start": pool.start, "remap_window_end": pool.end}
    monkeypatch.setattr(locate, "record_pools", lambda _: [pool, pool])
    with pytest.raises(ValueError, match="expected one"):
        locate.locate(image)


def test_primary_slots_can_be_outside_the_record_pool():
    slots = [(0x32E1E000, 5184), (0x3960F000, 5184)]
    image = Image(records(0x60200000, 15744, 5276, slots=slots))
    pool, = locate.record_pools(image)
    assert locate.jpeg_layout(image, pool) == {
        "remap_window_start": 0x32E1E000, "second_buffer_start": 0x3960F000,
        "remap_window_end": 0x3E3E5000,
    }


def test_one_pitched_slot_excludes_the_last_partial_page():
    image = Image(records(0x81400000, 15744, 5276, slots=[(0xF9637000, 5276)]))
    pool, = locate.record_pools(image)
    end = (0xF9637000 + 15744 * 5276) & ~4095
    assert locate.jpeg_layout(image, pool) == {
        "remap_window_start": 0xF9637000, "second_buffer_start": end, "remap_window_end": end,
    }


@pytest.mark.parametrize("other", [(0x32E1E000, 5184), (0x3960F000, 5183),
                                   (0x3960F000, 5277), (0x3960F001, 5184)])
def test_primary_slots_require_a_matching_disjoint_pair(other):
    slots = [(0x32E1E000, 5184)] + [other]
    image = Image(records(0x60200000, 15744, 5276, slots=slots))
    pool, = locate.record_pools(image)
    with pytest.raises(ValueError, match="primary"):
        locate.jpeg_layout(image, pool)


def test_duplicate_directory_reference_is_ambiguous():
    data = records(0x285DD000, 15744, 5276)
    assert not list(locate.record_pools(Image(data + struct.pack("<QQ", 1, 26 * 24))))
