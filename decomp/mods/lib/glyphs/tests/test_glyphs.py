"""Host tests for the portable glyph cache and UTF-8 helpers."""
import ctypes
from pathlib import Path

import pytest
from tools.ctest.ninja import HostBuilder, HostLink, HostObject


ROOT = Path(__file__).resolve().parents[5]
GLYPHS = Path(__file__).resolve().parents[1]

FREE, FILLED, RETIRING, ABSENT = 0, 1, 2, 3
SUBPIXEL = 8


class Glyph(ctypes.Structure):
    _fields_ = [
        ("code", ctypes.c_uint, 21), ("advance", ctypes.c_uint, 11),
        ("size", ctypes.c_uint), ("page", ctypes.c_ubyte),
        ("x", ctypes.c_ubyte), ("y", ctypes.c_ubyte),
        ("w", ctypes.c_ubyte), ("h", ctypes.c_ubyte),
        ("left", ctypes.c_byte), ("top", ctypes.c_byte),
        ("texels_per_pixel", ctypes.c_ubyte),
    ]


class GlyphPage(ctypes.Structure):
    _fields_ = [
        ("shelf_x", ctypes.c_uint), ("shelf_y", ctypes.c_uint),
        ("shelf_height", ctypes.c_uint), ("used", ctypes.c_uint),
        ("reuse_after", ctypes.c_uint), ("state", ctypes.c_uint),
    ]


class Glyphs(ctypes.Structure):
    _fields_ = [
        ("pages", ctypes.c_ubyte * (8 * 256 * 256)),
        ("glyphs", Glyph * 512),
        ("count", ctypes.c_uint),
        ("page_state", GlyphPage * 8),
        ("page", ctypes.c_uint),
        ("dirty", ctypes.c_uint),
        ("dirty_bounds", (ctypes.c_ushort * 4) * 8),
        ("access", ctypes.c_uint),
        ("frames_begun", ctypes.c_uint), ("frames_ended", ctypes.c_uint),
        ("evictions", ctypes.c_uint),
        ("tracking", ctypes.c_int),
        ("generation", ctypes.c_uint),
    ]


class GlyphWant(ctypes.Structure):
    _fields_ = [("code", ctypes.c_uint), ("size", ctypes.c_uint)]


class GlyphWants(ctypes.Structure):
    _fields_ = [
        ("entries", GlyphWant * 128),
        ("head", ctypes.c_uint), ("tail", ctypes.c_uint), ("dropped", ctypes.c_uint),
    ]


@pytest.fixture(scope="module")
def glyph_library():
    objects = tuple(
        HostObject(
            (GLYPHS / source).relative_to(ROOT),
            ("-std=c99", "-O2", "-fPIC"),
            ((GLYPHS / "include").relative_to(ROOT),),
            optional_warnings=False,
        )
        for source in ("glyphs.c", "wants.c", "tests/artwork_stub.c")
    )
    library_path = HostBuilder(ROOT).build_library(
        HostLink("glyphs-test", objects)
    )
    library = ctypes.CDLL(str(library_path))
    library.x70_glyphs_init.argtypes = [ctypes.POINTER(Glyphs), ctypes.c_int]
    library.x70_glyphs_init_deferred.argtypes = [ctypes.POINTER(Glyphs), ctypes.c_int]
    library.x70_glyphs_find.argtypes = [ctypes.POINTER(Glyphs), ctypes.c_uint, ctypes.c_uint]
    library.x70_glyphs_find.restype = ctypes.POINTER(Glyph)
    library.x70_glyphs_insert.argtypes = [
        ctypes.POINTER(Glyphs), ctypes.c_uint, ctypes.c_uint,
        ctypes.POINTER(ctypes.c_ubyte), ctypes.c_uint, ctypes.c_uint,
        ctypes.c_int, ctypes.c_int, ctypes.c_uint,
    ]
    library.x70_glyphs_advance.argtypes = [
        ctypes.POINTER(Glyphs), ctypes.POINTER(Glyph), ctypes.c_int]
    library.x70_glyphs_advance.restype = ctypes.c_int
    library.x70_glyphs_measure.argtypes = [
        ctypes.POINTER(Glyphs), ctypes.c_char_p, ctypes.c_uint,
        ctypes.c_uint, ctypes.c_int,
    ]
    library.x70_glyphs_measure.restype = ctypes.c_int
    library.x70_utf8_next.argtypes = [ctypes.POINTER(ctypes.c_char_p), ctypes.c_void_p]
    library.x70_utf8_next.restype = ctypes.c_uint
    for name in ("x70_glyphs_read_begin", "x70_glyphs_read_end",
                 "x70_glyphs_write_begin", "x70_glyphs_write_end",
                 "x70_glyphs_frame_begin", "x70_glyphs_frame_end", "x70_glyphs_retire",
                 "x70_glyphs_clear_idle", "x70_glyphs_free_pages"):
        getattr(library, name).argtypes = [ctypes.POINTER(Glyphs)]
    library.x70_glyphs_mark_pages.argtypes = [ctypes.POINTER(Glyphs), ctypes.c_uint]
    library.x70_glyph_wants_add.argtypes = [
        ctypes.POINTER(GlyphWants), ctypes.c_uint, ctypes.c_uint]
    library.x70_glyph_wants_take.argtypes = [
        ctypes.POINTER(GlyphWants), ctypes.POINTER(GlyphWant)]
    library.x70_glyph_wants_pending.argtypes = [ctypes.POINTER(GlyphWants)]
    return library


def initialized(library, tracking=0):
    glyphs = Glyphs()
    library.x70_glyphs_init(ctypes.byref(glyphs), tracking)
    return glyphs


def insert(library, glyphs, code, size, pixels, width, height, left=0, top=0, advance=1):
    alpha = (ctypes.c_ubyte * len(pixels))(*pixels)
    return library.x70_glyphs_insert(
        ctypes.byref(glyphs), code, size, alpha, width, height, left, top, int(advance * SUBPIXEL))


def find(library, glyphs, code, size=24):
    return library.x70_glyphs_find(ctypes.byref(glyphs), code, size)


def start_frame(library, glyphs, drawn=()):
    """Begins a frame that draws the glyphs with the given codes, still in flight."""
    assert library.x70_glyphs_frame_begin(ctypes.byref(glyphs)) == 1
    pages = 0
    for code in drawn:
        pages |= 1 << find(library, glyphs, code).contents.page
    library.x70_glyphs_mark_pages(ctypes.byref(glyphs), pages)
    library.x70_glyphs_read_end(ctypes.byref(glyphs))


def finish_frame(library, glyphs):
    library.x70_glyphs_frame_end(ctypes.byref(glyphs))


def frame(library, glyphs, drawn=()):
    start_frame(library, glyphs, drawn)
    finish_frame(library, glyphs)


def test_shelf_packing_lookup_and_spacing(glyph_library):
    glyphs = initialized(glyph_library)
    assert insert(glyph_library, glyphs, ord("A"), 24, [10, 20, 30, 40], 2, 2,
                  left=-1, top=3, advance=8) == 0
    glyph = glyph_library.x70_glyphs_find(ctypes.byref(glyphs), ord("A"), 24)
    assert glyph
    assert (glyph.contents.page, glyph.contents.x, glyph.contents.y) == (0, 1, 1)
    assert (glyph.contents.w, glyph.contents.h, glyph.contents.left,
            glyph.contents.top, glyph.contents.advance) == (2, 2, -1, 3, 8 * SUBPIXEL)
    assert [glyphs.pages[index] for index in (256, 257, 258, 259, 512, 513, 514, 515)] == \
        [0, 10, 20, 0, 0, 30, 40, 0]
    assert glyphs.dirty == 1
    assert glyph_library.x70_glyphs_advance(ctypes.byref(glyphs), glyph, -2 * SUBPIXEL) == 6 * SUBPIXEL
    assert glyph_library.x70_glyphs_measure(ctypes.byref(glyphs), b"AA", 2, 24, -2 * SUBPIXEL) == 12 * SUBPIXEL
    assert glyph_library.x70_glyphs_measure(ctypes.byref(glyphs), b"A?", 2, 24, -2 * SUBPIXEL) == -SUBPIXEL
    assert not glyph_library.x70_glyphs_find(ctypes.byref(glyphs), ord("A"), 28)
    assert insert(glyph_library, glyphs, ord(" "), 24, [], 0, 0, advance=4) == 0
    assert glyph_library.x70_glyphs_measure(ctypes.byref(glyphs), b"A A", 3, 24, -2 * SUBPIXEL) == 14 * SUBPIXEL


def test_font_tracking_adds_to_letter_spacing(glyph_library):
    glyphs = initialized(glyph_library, -2)
    assert insert(glyph_library, glyphs, ord("A"), 24, [255], 1, 1, advance=8) == 0
    glyph = glyph_library.x70_glyphs_find(ctypes.byref(glyphs), ord("A"), 24)
    assert glyph_library.x70_glyphs_advance(ctypes.byref(glyphs), glyph, 0) == 6 * SUBPIXEL
    assert glyph_library.x70_glyphs_advance(ctypes.byref(glyphs), glyph, SUBPIXEL) == 7 * SUBPIXEL
    assert glyph_library.x70_glyphs_measure(ctypes.byref(glyphs), b"AA", 2, 24, 0) == 12 * SUBPIXEL


def test_empty_zero_advance_glyph_does_not_add_tracking(glyph_library):
    glyphs = initialized(glyph_library)
    assert insert(glyph_library, glyphs, ord("A"), 24, [255], 1, 1, advance=8) == 0
    assert insert(glyph_library, glyphs, 0x2013, 24, [], 0, 0, advance=0) == 0
    glyph = glyph_library.x70_glyphs_find(ctypes.byref(glyphs), 0x2013, 24)
    for tracking in (-2, 0, 2):
        assert glyph_library.x70_glyphs_advance(ctypes.byref(glyphs), glyph, tracking * SUBPIXEL) == 0
        text = "A–A".encode("utf-8")
        assert glyph_library.x70_glyphs_measure(
            ctypes.byref(glyphs), text, len(text), 24, tracking * SUBPIXEL) == 2 * (8 + tracking) * SUBPIXEL


def test_pages_roll_over_and_report_full_while_latest_frame_draws_them(glyph_library):
    glyphs = initialized(glyph_library)
    # The frame in flight is the latest one, so every page it fills is in use.
    start_frame(glyph_library, glyphs)
    alpha = bytes(254 * 254)
    for code in range(1, 9):
        assert insert(glyph_library, glyphs, code, 24, alpha, 254, 254,
                      advance=254) == 0
    last = glyph_library.x70_glyphs_find(ctypes.byref(glyphs), 8, 24)
    assert last and last.contents.page == 7
    assert glyphs.dirty == 0xff
    assert [tuple(bounds) for bounds in glyphs.dirty_bounds] == [(0, 0, 256, 256)] * 8
    before = bytes(glyphs)
    assert insert(glyph_library, glyphs, 9, 24, alpha, 254, 254, advance=254) == -2
    assert bytes(glyphs) == before
    assert insert(glyph_library, glyphs, 9, 24, [1], 255, 1) == -1


@pytest.mark.parametrize("width,height", [(0, 0), (1, 1), (18, 24), (0, 24), (18, 0)])
def test_deferred_insert_overwrites_pixels_and_padding(glyph_library, width, height):
    glyphs = Glyphs()
    ctypes.memset(ctypes.byref(glyphs), 0xa5, ctypes.sizeof(glyphs))
    glyph_library.x70_glyphs_init_deferred(ctypes.byref(glyphs), 0)
    pixels = bytes((i * 37) & 255 for i in range(width * height))
    assert insert(glyph_library, glyphs, ord("A"), 24, pixels, width, height) == 0
    for row in range(height + 2):
        for column in range(width + 2):
            expected = (pixels[(row - 1) * width + column - 1]
                        if 0 < row <= height and 0 < column <= width else 0)
            assert glyphs.pages[row * 256 + column] == expected
    assert glyphs.pages[width + 2] == 0xa5
    assert glyphs.pages[(height + 2) * 256] == 0xa5


def test_dirty_bounds_reset_after_upload_and_include_cell_padding(glyph_library):
    glyphs = initialized(glyph_library)
    assert insert(glyph_library, glyphs, 1, 24, bytes(254 * 10), 254, 10) == 0
    assert tuple(glyphs.dirty_bounds[0]) == (0, 0, 256, 12)
    glyphs.dirty = 0
    assert insert(glyph_library, glyphs, 2, 24, bytes(254 * 5), 254, 5) == 0
    assert tuple(glyphs.dirty_bounds[0]) == (0, 12, 256, 19)
    assert insert(glyph_library, glyphs, 3, 24, bytes(254 * 2), 254, 2) == 0
    assert tuple(glyphs.dirty_bounds[0]) == (0, 12, 256, 23)
    assert glyphs.dirty == 1


def test_dirty_bounds_union_horizontal_cells_with_padding(glyph_library):
    glyphs = initialized(glyph_library)
    assert insert(glyph_library, glyphs, 1, 24, [1, 2, 3, 4], 2, 2) == 0
    first = find(glyph_library, glyphs, 1).contents
    assert (first.x, first.y) == (1, 1)
    assert tuple(glyphs.dirty_bounds[0]) == (0, 0, 4, 4)

    assert insert(glyph_library, glyphs, 2, 24, [5, 6, 7, 8], 2, 2) == 0
    second = find(glyph_library, glyphs, 2).contents
    assert (second.x, second.y) == (5, 1)
    assert tuple(glyphs.dirty_bounds[0]) == (0, 0, 8, 4)


def test_glyph_capacity_is_bounded(glyph_library):
    glyphs = initialized(glyph_library)
    for code in range(1, 513):
        assert insert(glyph_library, glyphs, code, 12, [code & 255], 1, 1) == 0
    assert glyphs.count == 512
    assert insert(glyph_library, glyphs, 513, 12, [1], 1, 1) == -2


def test_utf8_valid_supplementary_and_invalid_sequences(glyph_library):
    raw = "Aé言😀".encode("utf-8")
    buffer = ctypes.create_string_buffer(raw)
    cursor = ctypes.cast(buffer, ctypes.c_char_p)
    end = ctypes.c_void_p(ctypes.addressof(buffer) + len(raw))
    assert [glyph_library.x70_utf8_next(ctypes.byref(cursor), end)
            for _ in range(4)] == [ord("A"), 0xE9, 0x8A00, 0x1F600]
    assert ctypes.cast(cursor, ctypes.c_void_p).value == end.value

    invalid = ctypes.create_string_buffer(b"\xe2\x82")
    cursor = ctypes.cast(invalid, ctypes.c_char_p)
    end = ctypes.c_void_p(ctypes.addressof(invalid) + 2)
    assert glyph_library.x70_utf8_next(ctypes.byref(cursor), end) == 0xFFFD
    assert glyph_library.x70_utf8_next(ctypes.byref(cursor), end) == 0xFFFD


def test_lookup_after_unsorted_insert_and_replacement(glyph_library):
    glyphs = initialized(glyph_library)
    keys = [(0x1f431, 32), (65, 24), (0xf704, 36), (64, 32), (0x3042, 24)]
    for index, (code, size) in enumerate(keys):
        assert insert(glyph_library, glyphs, code, size, [index + 1], 1, 1,
                      advance=index + 2) == 0
        for previous, (old_code, old_size) in enumerate(keys[:index + 1]):
            glyph = glyph_library.x70_glyphs_find(ctypes.byref(glyphs), old_code, old_size)
            assert glyph and glyph.contents.advance == (previous + 2) * SUBPIXEL
            assert glyphs.pages[glyph.contents.page * 256 * 256 + glyph.contents.y * 256 + glyph.contents.x] == previous + 1
    assert [(g.size, g.code) for g in glyphs.glyphs[:glyphs.count]] == sorted(
        (size, code) for code, size in keys)
    assert not glyph_library.x70_glyphs_find(ctypes.byref(glyphs), 64, 24)
    assert insert(glyph_library, glyphs, 65, 24, [99], 1, 1, advance=7) == 0
    assert glyphs.count == len(keys)
    glyph = glyph_library.x70_glyphs_find(ctypes.byref(glyphs), 65, 24)
    assert glyph.contents.advance == 7 * SUBPIXEL
    assert glyphs.pages[glyph.contents.page * 256 * 256 + glyph.contents.y * 256 + glyph.contents.x] == 99


def test_generation_advances_when_the_table_changes_order(glyph_library):
    glyphs = initialized(glyph_library)
    start = glyphs.generation
    assert start
    assert insert(glyph_library, glyphs, 65, 24, [1], 1, 1) == 0
    assert glyphs.generation == start + 1
    # A replaced cell keeps its index.
    assert insert(glyph_library, glyphs, 65, 24, [2], 1, 1, advance=3) == 0
    assert glyphs.generation == start + 1
    assert insert(glyph_library, glyphs, 64, 24, [3], 1, 1) == 0
    assert glyphs.generation == start + 2
    assert glyph_library.x70_glyphs_clear_idle(ctypes.byref(glyphs)) == 1
    assert glyphs.count == 0 and glyphs.generation == start + 3
    glyph_library.x70_glyphs_init(ctypes.byref(glyphs), 0)
    assert glyphs.generation == start + 4


def test_least_recently_used_page_is_evicted_and_reused(glyph_library):
    glyphs = initialized(glyph_library)
    alpha = bytes(254 * 254)
    for code in range(1, 9):
        assert insert(glyph_library, glyphs, code, 24, alpha, 254, 254, advance=254) == 0
        frame(glyph_library, glyphs, drawn=[code])
    # Filling the eighth page retires page 0, the least recently used one,
    # at once so that a page is reusable for the next insertion.
    assert [glyphs.page_state[i].state for i in range(8)] == [RETIRING] + [FILLED] * 7
    assert glyphs.evictions == 1
    assert not find(glyph_library, glyphs, 1)

    assert insert(glyph_library, glyphs, 9, 24, alpha, 254, 254, advance=254) == 0
    assert find(glyph_library, glyphs, 9).contents.page == 0
    # Page 1 is now the least recently used, so it is retired for the next insertion.
    assert not find(glyph_library, glyphs, 2)
    for code in range(3, 10):
        assert find(glyph_library, glyphs, code)
    assert glyphs.evictions == 2


def test_retired_page_waits_for_frame_in_flight(glyph_library):
    glyphs = initialized(glyph_library)
    alpha = bytes(254 * 254)
    for code in range(1, 8):
        assert insert(glyph_library, glyphs, code, 24, alpha, 254, 254, advance=254) == 0
        frame(glyph_library, glyphs, drawn=[code])
    start_frame(glyph_library, glyphs)
    assert insert(glyph_library, glyphs, 8, 24, alpha, 254, 254, advance=254) == 0
    assert glyphs.page_state[0].state == RETIRING
    assert glyphs.page_state[0].reuse_after == 8
    assert not find(glyph_library, glyphs, 1)

    before = bytes(glyphs)
    assert insert(glyph_library, glyphs, 9, 24, alpha, 254, 254, advance=254) == -3
    assert bytes(glyphs) == before
    finish_frame(glyph_library, glyphs)
    assert insert(glyph_library, glyphs, 9, 24, alpha, 254, 254, advance=254) == 0
    assert find(glyph_library, glyphs, 9).contents.page == 0


def test_pages_drawn_by_latest_frame_are_never_evicted(glyph_library):
    glyphs = initialized(glyph_library)
    alpha = bytes(254 * 254)
    for code in range(1, 8):
        assert insert(glyph_library, glyphs, code, 24, alpha, 254, 254, advance=254) == 0
        frame(glyph_library, glyphs, drawn=[code])

    # Frame 8 draws every glyph so far, then glyph 8 fills the last page.
    start_frame(glyph_library, glyphs, drawn=range(1, 8))
    assert insert(glyph_library, glyphs, 8, 24, alpha, 254, 254, advance=254) == 0
    assert glyphs.evictions == 0
    before = bytes(glyphs)
    assert insert(glyph_library, glyphs, 9, 24, alpha, 254, 254, advance=254) == -2
    assert bytes(glyphs) == before
    finish_frame(glyph_library, glyphs)

    # Frame 9 draws only glyph 8. Page 0 is the least recently used page,
    # and no frame is in flight, so it is reused at once.
    frame(glyph_library, glyphs, drawn=[8])
    assert insert(glyph_library, glyphs, 9, 24, alpha, 254, 254, advance=254) == 0
    assert find(glyph_library, glyphs, 9).contents.page == 0
    assert find(glyph_library, glyphs, 8).contents.page == 7
    assert not find(glyph_library, glyphs, 1)
    assert glyphs.evictions == 2


def test_a_screen_scattered_over_every_page_fits_once_the_cache_is_emptied(glyph_library):
    """Each page keeps one glyph of the screen: no page can go for the rest of it."""
    glyphs = initialized(glyph_library)
    old, cell = bytes(254 * 200), bytes(250 * 50)
    for page in range(7):
        assert insert(glyph_library, glyphs, 100 + page, 24, old, 254, 200, advance=254) == 0
        assert insert(glyph_library, glyphs, page + 1, 24, cell, 250, 50, advance=250) == 0
        frame(glyph_library, glyphs, drawn=[page + 1])
    screen = range(1, 13)
    drawn = [code for code in screen if find(glyph_library, glyphs, code)]
    assert len({find(glyph_library, glyphs, code).contents.page for code in drawn}) == len(drawn)
    start_frame(glyph_library, glyphs, drawn=drawn)
    finish_frame(glyph_library, glyphs)
    results = [insert(glyph_library, glyphs, code, 24, cell, 250, 50, advance=250)
               for code in screen if not find(glyph_library, glyphs, code)]
    assert -2 in results
    assert glyph_library.x70_glyphs_clear_idle(ctypes.byref(glyphs)) == 1
    evictions = glyphs.evictions
    for code in screen:
        assert insert(glyph_library, glyphs, code, 24, cell, 250, 50, advance=250) == 0
    assert all(find(glyph_library, glyphs, code) for code in screen)
    assert glyphs.evictions == evictions


def test_a_full_table_evicts_the_page_being_filled(glyph_library):
    """All 512 entries used, every page but the fill page drawn by the latest frame: the
    X-E2S film picker over a page of condensed row names. No later insertion can fit until
    a page goes, so the frame that wants it would hold for its whole wait."""
    glyphs = initialized(glyph_library)
    cell = bytes(30 * 30)
    for code in range(1, 513):
        width = 30 if code <= 448 else 1
        assert insert(glyph_library, glyphs, code, 24, cell[:width * width], width, width) == 0
    fill = glyphs.page
    kept = [code for code in range(1, 513)
            if find(glyph_library, glyphs, code).contents.page != fill]
    assert glyphs.count == 512 and glyphs.evictions == 0 and kept

    start_frame(glyph_library, glyphs, drawn=kept)
    # The frame in flight may still draw from the page, so its pixels stay until it ends.
    assert insert(glyph_library, glyphs, 600, 24, [1], 1, 1) in (0, -3)
    assert glyphs.evictions == 1 and glyphs.page_state[fill].state == RETIRING
    finish_frame(glyph_library, glyphs)
    assert insert(glyph_library, glyphs, 600, 24, [1], 1, 1) == 0
    assert find(glyph_library, glyphs, 600)
    assert all(find(glyph_library, glyphs, code) for code in kept)


def limited(library, count):
    """A cache whose owner gave `count` pages: the others are absent. Their
    pixels hold a mark that no operation may change."""
    glyphs = Glyphs()
    ctypes.memset(ctypes.byref(glyphs), 0x5a, ctypes.sizeof(glyphs))
    library.x70_glyphs_init_deferred(ctypes.byref(glyphs), 0)
    for page in range(count, 8):
        glyphs.page_state[page].state = ABSENT
    return glyphs


def absent_pixels_untouched(glyphs, count):
    page_bytes = 256 * 256
    raw = bytes(glyphs.pages)
    return raw[count * page_bytes:] == b"\x5a" * ((8 - count) * page_bytes)


def test_absent_pages_are_never_counted_filled_or_evicted(glyph_library):
    glyphs = limited(glyph_library, 2)
    alpha = bytes(254 * 254)
    assert glyph_library.x70_glyphs_free_pages(ctypes.byref(glyphs)) == 2
    for code in range(1, 7):
        assert insert(glyph_library, glyphs, code, 24, alpha, 254, 254, advance=254) == 0
        assert find(glyph_library, glyphs, code).contents.page in (0, 1)
        frame(glyph_library, glyphs, drawn=[code])
        assert [glyphs.page_state[i].state for i in range(2, 8)] == [ABSENT] * 6
    # The two pages take turns: from the third glyph on, each insertion
    # evicts the page the latest frame did not draw.
    assert glyphs.evictions == 4
    assert [bool(find(glyph_library, glyphs, code)) for code in range(1, 7)] == [False] * 4 + [True] * 2
    assert absent_pixels_untouched(glyphs, 2)
    assert glyph_library.x70_glyphs_free_pages(ctypes.byref(glyphs)) == 0


def test_two_pages_keep_what_the_latest_frame_drew(glyph_library):
    glyphs = limited(glyph_library, 2)
    alpha = bytes(254 * 254)
    assert insert(glyph_library, glyphs, 1, 24, alpha, 254, 254, advance=254) == 0
    assert insert(glyph_library, glyphs, 2, 24, alpha, 254, 254, advance=254) == 0
    frame(glyph_library, glyphs, drawn=[1, 2])
    before = bytes(glyphs)
    assert insert(glyph_library, glyphs, 3, 24, alpha, 254, 254, advance=254) == -2
    assert bytes(glyphs) == before
    frame(glyph_library, glyphs, drawn=[2])
    assert insert(glyph_library, glyphs, 3, 24, alpha, 254, 254, advance=254) == 0
    assert find(glyph_library, glyphs, 3).contents.page == 0
    assert find(glyph_library, glyphs, 2).contents.page == 1
    assert not find(glyph_library, glyphs, 1)
    assert absent_pixels_untouched(glyphs, 2)


def test_one_page_is_full_until_the_owner_clears_it(glyph_library):
    glyphs = limited(glyph_library, 1)
    # Small cells: the page takes many before it is full.
    cell = bytes([7]) * (30 * 40)
    code = 0
    while True:
        code += 1
        result = insert(glyph_library, glyphs, code, 24, cell, 30, 40, advance=30)
        if result:
            break
        frame(glyph_library, glyphs)
    assert result == -2
    assert code - 1 == 8 * 6  # 32 by 42 cells with padding on a 256 page
    assert glyphs.evictions == 0
    assert all(find(glyph_library, glyphs, c).contents.page == 0 for c in range(1, code))
    assert absent_pixels_untouched(glyphs, 1)
    assert glyph_library.x70_glyphs_clear_idle(ctypes.byref(glyphs)) == 1
    assert glyphs.count == 0 and glyphs.page_state[0].state == RETIRING
    assert insert(glyph_library, glyphs, code, 24, cell, 30, 40, advance=30) == 0
    assert find(glyph_library, glyphs, code).contents.page == 0
    assert [glyphs.page_state[i].state for i in range(1, 8)] == [ABSENT] * 7
    assert absent_pixels_untouched(glyphs, 1)


def test_one_page_clear_waits_for_a_frame_in_flight(glyph_library):
    glyphs = limited(glyph_library, 1)
    assert insert(glyph_library, glyphs, 1, 24, [1], 1, 1) == 0
    start_frame(glyph_library, glyphs, drawn=[1])
    assert glyph_library.x70_glyphs_clear_idle(ctypes.byref(glyphs)) == 0
    assert find(glyph_library, glyphs, 1)
    finish_frame(glyph_library, glyphs)
    assert glyph_library.x70_glyphs_clear_idle(ctypes.byref(glyphs)) == 1
    assert not find(glyph_library, glyphs, 1)


def test_wanted_list_dedupes_keeps_order_and_counts_drops(glyph_library):
    wants = GlyphWants()
    lib = glyph_library

    def add(code, size):
        return lib.x70_glyph_wants_add(ctypes.byref(wants), code, size)

    def take():
        out = GlyphWant()
        result = lib.x70_glyph_wants_take(ctypes.byref(wants), ctypes.byref(out))
        return result, out.code, out.size

    def pending():
        return lib.x70_glyph_wants_pending(ctypes.byref(wants))

    assert add(0x41, 24) == 0
    assert add(0x42, 24) == 0
    assert add(0x41, 24) == 0
    assert add(0x41, 36) == 0
    assert pending()
    assert wants.head == 3
    assert take() == (1, 0x41, 24)
    assert take() == (1, 0x42, 24)
    assert take() == (1, 0x41, 36)
    assert take()[0] == 0
    assert not pending()
    assert wants.dropped == 0

    for code in range(1, 129):
        assert add(code, 24) == 0
    assert add(129, 24) == -1
    assert wants.dropped == 1
    assert add(1, 24) == 0  # Already queued: found before the full check.
    assert wants.dropped == 1
    assert take() == (1, 1, 24)


def test_wanted_list_wraps_free_running_indices(glyph_library):
    wants = GlyphWants()
    wants.head = wants.tail = 0xFFFFFFFE
    lib = glyph_library
    for batch in range(0, 300, 3):
        codes = range(batch + 1, batch + 4)
        for code in codes:
            assert lib.x70_glyph_wants_add(ctypes.byref(wants), code, 24) == 0
        # The dedupe scan crosses the wrap of the free-running indices.
        assert lib.x70_glyph_wants_add(ctypes.byref(wants), codes[0], 24) == 0
        for code in codes:
            out = GlyphWant()
            assert lib.x70_glyph_wants_take(ctypes.byref(wants), ctypes.byref(out)) == 1
            assert (out.code, out.size) == (code, 24)
    assert not lib.x70_glyph_wants_pending(ctypes.byref(wants))
    assert wants.head == wants.tail == 298


def test_read_and_write_locks_exclude_each_other(glyph_library):
    glyphs = initialized(glyph_library)
    lib = glyph_library
    ref = ctypes.byref(glyphs)

    assert lib.x70_glyphs_read_begin(ref) == 1
    assert lib.x70_glyphs_read_begin(ref) == 1
    assert lib.x70_glyphs_write_begin(ref) == 0
    lib.x70_glyphs_read_end(ref)
    lib.x70_glyphs_read_end(ref)

    assert lib.x70_glyphs_write_begin(ref) == 1
    assert lib.x70_glyphs_read_begin(ref) == 0
    assert lib.x70_glyphs_write_begin(ref) == 0
    assert lib.x70_glyphs_frame_begin(ref) == 0
    assert glyphs.frames_begun == 0
    lib.x70_glyphs_write_end(ref)

    assert lib.x70_glyphs_frame_begin(ref) == 1
    assert glyphs.frames_begun == 1
    lib.x70_glyphs_read_end(ref)
    lib.x70_glyphs_frame_end(ref)
    assert glyphs.frames_ended == 1
    assert glyphs.access == 0
    assert lib.x70_glyphs_write_begin(ref) == 1
    lib.x70_glyphs_write_end(ref)


def test_retire_waits_for_no_user_and_blocks_new_ones(glyph_library):
    lib = glyph_library
    glyphs = initialized(lib)
    ref = ctypes.byref(glyphs)

    # A reader keeps the atlas: not idle yet, but nothing new can begin.
    assert lib.x70_glyphs_read_begin(ref) == 1
    assert lib.x70_glyphs_retire(ref) == 0
    assert lib.x70_glyphs_read_begin(ref) == 0
    assert lib.x70_glyphs_write_begin(ref) == 0
    assert lib.x70_glyphs_frame_begin(ref) == 0
    lib.x70_glyphs_read_end(ref)
    assert lib.x70_glyphs_retire(ref) == 1
    assert lib.x70_glyphs_retire(ref) == 1
    assert lib.x70_glyphs_read_begin(ref) == 0
    assert lib.x70_glyphs_write_begin(ref) == 0
    assert glyphs.frames_begun == 0

    # A writer mid-insert keeps it until its write_end.
    glyphs = initialized(lib)
    ref = ctypes.byref(glyphs)
    assert lib.x70_glyphs_write_begin(ref) == 1
    assert lib.x70_glyphs_retire(ref) == 0
    lib.x70_glyphs_write_end(ref)
    assert lib.x70_glyphs_retire(ref) == 1

    # A frame in flight (built, not yet uploaded and drawn) keeps it.
    glyphs = initialized(lib)
    ref = ctypes.byref(glyphs)
    start_frame(lib, glyphs)
    assert lib.x70_glyphs_retire(ref) == 0
    finish_frame(lib, glyphs)
    assert lib.x70_glyphs_retire(ref) == 1


def test_registered_font_styles_have_distinct_cells_and_fractional_advances(glyph_library):
    glyphs = Glyphs()
    glyph_library.x70_glyphs_init(ctypes.byref(glyphs), 0)
    regular, semibold = 120, (1 << 16) | 120
    assert insert(glyph_library, glyphs, ord("G"), regular, [255], 1, 1, advance=90) == 0
    assert insert(glyph_library, glyphs, ord("G"), semibold, [127], 1, 1, advance=87.375) == 0
    first = glyph_library.x70_glyphs_find(ctypes.byref(glyphs), ord("G"), regular).contents
    second = glyph_library.x70_glyphs_find(ctypes.byref(glyphs), ord("G"), semibold).contents
    assert first.advance == 90 * SUBPIXEL
    assert second.advance == 699
    assert glyph_library.x70_glyphs_measure(ctypes.byref(glyphs), b"GG", 2, semibold, -38) == 1322


def test_compact_glyph_preserves_high_code_point_and_maximum_advance(glyph_library):
    glyphs = initialized(glyph_library)
    code = 0x10FFFF
    assert ctypes.sizeof(Glyph) == 16
    assert insert(glyph_library, glyphs, code, 24, [], 0, 0, advance=255) == 0
    assert insert(glyph_library, glyphs, code, 24, [], 0, 0, advance=256) == -1
    assert insert(glyph_library, glyphs, code + 1, 24, [], 0, 0, advance=1) == -1
    glyph = find(glyph_library, glyphs, code).contents
    assert glyph.code == code
    assert glyph.advance == 255 * SUBPIXEL
