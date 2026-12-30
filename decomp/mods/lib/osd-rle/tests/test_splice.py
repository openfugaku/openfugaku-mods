"""Host tests for osd_rle_splice_row and osd_rle_recolor_span against a Python reference."""
import ctypes
import random
from pathlib import Path

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
ROW_PIXELS = 912
SLOT = 3648
RUN = 5
DUMPS = ROOT / ".tools/shared-runtime/xh2-o224-results"


@pytest.fixture(scope="module")
def lib():
    obj = HostObject(LIB / "osd_rle.c", ("-fPIC", "-I", str(LIB / "include")))
    path = HostBuilder(ROOT, cc="cc").build_library(HostLink("osd-rle-splice", (obj,)))
    dll = ctypes.CDLL(str(path))
    dll.osd_rle_splice_row.restype = ctypes.c_uint
    dll.osd_rle_splice_row.argtypes = [
        ctypes.c_void_p, ctypes.c_uint, ctypes.c_char_p, ctypes.c_uint, ctypes.c_uint,
        ctypes.c_char_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_uint)]
    dll.osd_rle_recolor_span.restype = None
    dll.osd_rle_recolor_span.argtypes = [
        ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_void_p]
    return dll


def encode(runs):
    """runs: list of (color, length); color = alpha | b << 8 | g << 16 | r << 24."""
    out = bytearray()
    for color, length in runs:
        assert 1 <= length <= 256
        out += bytes([color & 255, color >> 8 & 255, color >> 16 & 255, color >> 24 & 255, length - 1])
    return bytes(out)


def decode(data):
    assert len(data) % RUN == 0
    pixels = []
    for i in range(0, len(data), RUN):
        color = int.from_bytes(data[i:i + 4], "little")
        pixels += [color] * (data[i + 4] + 1)
    return pixels


def row_of(*lengths):
    """A stock row of runs with the given pixel counts (split at 256), distinct colors."""
    runs = []
    for color, length in enumerate(lengths, 1):
        while length:
            runs.append((color, min(length, 256)))
            length -= runs[-1][1]
    assert sum(n for _, n in runs) == ROW_PIXELS
    return encode(runs)


def random_row(rng, max_run=256):
    runs, left = [], ROW_PIXELS
    while left:
        n = min(left, rng.randint(1, rng.choice((3, 40, max_run))))
        runs.append((rng.getrandbits(32), n))
        left -= n
    return encode(runs)


def palette_of(rng):
    return [rng.getrandbits(32) for _ in range(256)]


def splice(lib, row, x, source, scale, palette, capacity=SLOT):
    out = ctypes.create_string_buffer(capacity)
    pal = (ctypes.c_uint * 256)(*palette)
    offset = ctypes.c_uint(0xDEAD)
    n = lib.osd_rle_splice_row(out, capacity, row, len(row), x, bytes(source), len(source),
                               scale, pal, ctypes.byref(offset))
    return n, out.raw[:n], offset.value


def span_bytes(width, scale):
    return width * -(-scale // 256) * RUN


def check(lib, row, x, source, scale, palette):
    n, new, offset = splice(lib, row, x, source, scale, palette)
    assert n, "unexpected refusal"
    before, after = decode(row), decode(new)
    assert len(after) == ROW_PIXELS
    end = x + len(source) * scale
    assert after[:x] == before[:x]
    assert after[end:] == before[end:]
    assert after[x:end] == [palette[s] for s in source for _ in range(scale)]
    # The span's runs sit at the reported offset with the predicted length.
    assert decode(new[:offset]) == before[:x]
    assert decode(new[offset:offset + span_bytes(len(source), scale)]) == after[x:end]
    assert decode(new[offset + span_bytes(len(source), scale):]) == before[end:]
    return new, offset


@pytest.mark.parametrize("seed", range(40))
def test_random_rows_and_spans(lib, seed):
    rng = random.Random(seed)
    for _ in range(30):
        row = random_row(rng)
        scale = rng.choice((1, 2, 4, 7, 300))
        width = rng.randint(1, max(1, min(60, ROW_PIXELS // scale)))
        x = rng.randint(0, ROW_PIXELS - width * scale)
        source = [rng.randrange(256) for _ in range(width)]
        check(lib, row, x, source, scale, palette_of(rng))


def test_layout_independent_of_colors(lib):
    rng = random.Random(5)
    row = random_row(rng)
    lengths = set()
    for _ in range(5):
        new, offset = check(lib, row, 100, [rng.randrange(256) for _ in range(30)], 4, palette_of(rng))
        lengths.add((len(new), offset,
                     bytes(new[offset + i * RUN + 4] for i in range(30))))
    assert len(lengths) == 1


@pytest.mark.parametrize("scale", (1, 4, 300))
def test_edges(lib, scale):
    rng = random.Random(scale)
    pal = palette_of(rng)
    width = 3 if scale == 300 else 20
    src = [rng.randrange(256) for _ in range(width)]
    row = random_row(rng, 8)
    check(lib, row, 0, src, scale, pal)
    check(lib, row, ROW_PIXELS - width * scale, src, scale, pal)


def test_straddling_runs(lib):
    pal = palette_of(random.Random(1))
    src = [1, 2, 3, 4]  # span [100, 116)
    check(lib, row_of(106, 806), 100, src, 4, pal)             # straddles the left edge
    check(lib, row_of(105, 12, 795), 100, src, 4, pal)         # straddles the right edge
    check(lib, row_of(90, 40, 782), 100, src, 4, pal)          # one run straddles both
    check(lib, row_of(912), 300, [5] * 10, 4, pal)             # long run covers the span
    check(lib, row_of(100, 16, 796), 100, src, 4, pal)         # both edges on run boundaries
    check(lib, row_of(100, 16, 796), 0, [1] * 25, 4, pal)
    check(lib, row_of(100, 16, 796), 116, [1] * 10, 4, pal)
    check(lib, row_of(100, 16, 796), 99, [1] * 5, 4, pal)
    check(lib, row_of(100, 16, 796), 101, [1] * 5, 4, pal)


def test_full_width_span(lib):
    pal = palette_of(random.Random(3))
    row = row_of(912)
    new, offset = check(lib, row, 0, [3] * 228, 4, pal)
    assert offset == 0 and len(new) == 228 * RUN
    n, new, offset = splice(lib, row, 0, [3, 4, 5], 304, pal)  # scale above 256: two runs each
    assert n == 6 * RUN and offset == 0
    assert decode(new) == [pal[s] for s in (3, 4, 5) for _ in range(304)]
    n, new, offset = splice(lib, row, 0, [3] * 912, 1, pal, capacity=912 * RUN)
    assert n == 912 * RUN and decode(new) == [pal[3]] * 912


def test_refusals(lib):
    pal = palette_of(random.Random(4))
    good = row_of(456, 456)
    src = [1, 2, 3]

    def refused(row, x=10, source=src, scale=4, capacity=SLOT):
        return splice(lib, row, x, source, scale, pal, capacity)[0] == 0

    assert not refused(good)
    assert refused(good[:-1])                                   # bad byte count
    assert refused(good + b"\0")
    assert refused(b"")
    assert refused(encode([(1, 256), (2, 199)]))                # short sum
    assert refused(encode([(1, 256), (2, 256), (3, 256), (4, 145)]))  # long sum
    assert not refused(good, x=ROW_PIXELS - 12)
    assert refused(good, x=ROW_PIXELS - 11)                     # past 912
    assert refused(good, x=ROW_PIXELS)
    assert refused(good, x=0xFFFFFFF0)
    assert refused(good, source=[], scale=4)                    # zero width
    assert refused(good, scale=0)
    assert refused(good, scale=0xFFFFFFFF)
    need = splice(lib, good, 10, src, 4, pal)[0]
    assert not refused(good, capacity=need)
    for capacity in range(need):
        assert refused(good, capacity=capacity)
    # A row of single-pixel runs fills its 3,648-byte slot to 3,640 bytes.
    full = encode([(i + 1, 1) for i in range(728)] + [(1, 184)])
    assert len(full) == 729 * RUN
    assert not refused(full, x=10, source=[1], scale=1, capacity=len(full))
    assert refused(full, x=10, source=[1], scale=1, capacity=len(full) - 1)
    assert refused(full, x=10, source=[1] * 3, scale=1, capacity=len(full) - 1)


def test_recolor(lib):
    rng = random.Random(11)
    for scale in (1, 4, 300):
        width = 3 if scale == 300 else 17
        row = random_row(rng)
        x = rng.randint(0, ROW_PIXELS - width * scale)
        pal = palette_of(rng)
        src = [rng.randrange(256) for _ in range(width)]
        n, new, offset = splice(lib, row, x, src, scale, pal)
        assert n
        buf = ctypes.create_string_buffer(new, n)
        pal2 = palette_of(rng)
        src2 = [rng.randrange(256) for _ in range(width)]
        lib.osd_rle_recolor_span(ctypes.addressof(buf) + offset, bytes(src2), width, scale,
                                 (ctypes.c_uint * 256)(*pal2))
        after = buf.raw
        length = span_bytes(width, scale)
        colorless = bytearray(after)
        for i in range(offset, offset + length, RUN):
            assert after[i + 4] == new[i + 4]
            colorless[i:i + 4] = new[i:i + 4]
        assert bytes(colorless) == new
        assert decode(after)[x:x + width * scale] == [pal2[s] for s in src2 for _ in range(scale)]


def test_recorded_stock_rows(lib):
    if not DUMPS.is_dir():
        pytest.skip("recorded O224 overlay dumps are not present")
    rng = random.Random(9)
    pal = palette_of(rng)
    src = [rng.randrange(256) for _ in range(52)]
    checked = 0
    for dump in sorted(DUMPS.glob("OSD*.BIN")):
        data = dump.read_bytes()
        for r in range(len(data) // SLOT):
            slot = data[r * SLOT:(r + 1) * SLOT]
            # Row length: stock rows end where the runs reach 912 pixels.
            total = at = 0
            while at + RUN <= len(slot) and total < ROW_PIXELS:
                total += slot[at + 4] + 1
                at += RUN
            if total != ROW_PIXELS:
                continue
            check(lib, slot[:at], 8, src, 4, pal)
            checked += 1
    if not checked:
        pytest.skip("no parsable rows in the recorded dumps")
