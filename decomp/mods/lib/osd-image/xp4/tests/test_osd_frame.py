"""lib/osd-image on the X-Processor 4: blending and clipping on the host, with the library's own source."""
import ctypes
import shutil
import subprocess
from pathlib import Path

import pytest

XP4 = Path(__file__).resolve().parents[1]
pytestmark = pytest.mark.skipif(shutil.which('gcc') is None, reason='needs a host C compiler')


@pytest.fixture(scope='module')
def lib(tmp_path_factory):
    target = tmp_path_factory.mktemp('osd_frame') / 'osd_frame.so'
    subprocess.run(['gcc', '-shared', '-fPIC', '-O2', '-Wall', '-Werror', f'-I{XP4 / "include"}',
                    str(XP4 / 'osd_image.c'), '-o', str(target)], check=True)
    lib = ctypes.CDLL(str(target))
    lib.x70_osd_blend.restype = ctypes.c_uint
    lib.x70_osd_blend.argtypes = [ctypes.c_uint, ctypes.c_uint]
    lib.x70_osd_fill_rect.restype = ctypes.c_uint
    lib.x70_osd_fill_rect.argtypes = [ctypes.c_int] * 4 + [ctypes.c_uint]
    lib.x70_osd_fill_rect_under.restype = ctypes.c_uint
    lib.x70_osd_fill_rect_under.argtypes = [ctypes.c_int] * 4 + [ctypes.c_uint]
    lib.x70_osd_frame_begin.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint]
    lib.x70_osd_frame_stride.argtypes = [ctypes.c_uint]
    lib.x70_osd_frame_window.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_uint]
    lib.x70_osd_frame_dirty_rows.argtypes = [ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int)]
    lib.x70_osd_frame_dirty_rect.argtypes = [ctypes.POINTER(ctypes.c_int)] * 4
    lib.x70_osd_frame_row_dirty.restype = ctypes.c_int
    lib.x70_osd_frame_row_dirty.argtypes = [ctypes.c_int]
    return lib


def frame(argb):
    """An ARGB word as a frame word: memory bytes A,B,G,R."""
    return (argb << 8 | argb >> 24) & 0xffffffff


def argb(word):
    return (word >> 8 | word << 24) & 0xffffffff


def reference(dst, src):
    """Round-half-up straight-alpha source over, ARGB words."""
    a = src >> 24
    channel = lambda d, s: (s * a + d * (255 - a) + 127) // 255
    out_a = a + ((dst >> 24) * (255 - a) + 127) // 255
    return (out_a << 24 | channel((dst >> 16) & 255, (src >> 16) & 255) << 16
            | channel((dst >> 8) & 255, (src >> 8) & 255) << 8 | channel(dst & 255, src & 255))


def test_frame_pixels_are_alpha_blue_green_red_bytes(lib):
    pixel = (ctypes.c_uint * 1)(0)
    lib.x70_osd_frame_begin(pixel, 1, 1, 0)
    assert lib.x70_osd_fill_rect(0, 0, 1, 1, 0xff2080e0) == 1
    lib.x70_osd_frame_end()
    assert bytes(pixel) == bytes([0xff, 0xe0, 0x80, 0x20])


def test_opaque_and_transparent_sources(lib):
    assert lib.x70_osd_blend(frame(0xff102030), 0xff2080e0) == frame(0xff2080e0)
    assert lib.x70_osd_blend(frame(0xff102030), 0x00ffffff) == frame(0xff102030)


def test_blend_matches_the_rounded_reference_for_every_alpha(lib):
    for a in range(256):
        for dst, color in ((0xff000000, 0x00ffffff), (0xff102030, 0x0080c0e0), (0x80ffffff, 0x00000000)):
            src = a << 24 | color
            got = argb(lib.x70_osd_blend(frame(dst), src))
            if a in (0, 255):
                assert got == (dst if a == 0 else src)
                continue
            want = reference(dst, src)
            for shift in (0, 8, 16, 24):
                assert abs(((got >> shift) & 255) - ((want >> shift) & 255)) <= 1, (a, hex(dst), hex(src))


def test_fill_clips_to_the_frame_and_counts_pixels(lib):
    w, h = 8, 6
    black = frame(0xff000000)
    pixels = (ctypes.c_uint * (w * h))(*[black] * (w * h))
    assert lib.x70_osd_fill_rect(0, 0, 2, 2, 0xffffffff) == 0     # outside a frame
    lib.x70_osd_frame_begin(pixels, w, h, 0)
    assert lib.x70_osd_fill_rect(-2, -2, 4, 4, 0xff112233) == 4
    assert lib.x70_osd_fill_rect(6, 4, 10, 10, 0xff445566) == 4
    assert lib.x70_osd_fill_rect(8, 0, 3, 3, 0xff778899) == 0
    assert lib.x70_osd_fill_rect(1, 1, 0, 3, 0xff778899) == 0
    assert lib.x70_osd_fill_rect(3, 3, 1, 1, 0x00ffffff) == 0     # fully transparent
    assert (pixels[0], pixels[1 * w + 1], pixels[2]) == (frame(0xff112233), frame(0xff112233), black)
    assert (pixels[5 * w + 7], pixels[4 * w + 6], pixels[3 * w + 5]) == (frame(0xff445566), frame(0xff445566), black)
    lib.x70_osd_frame_end()
    assert lib.x70_osd_fill_rect(0, 0, 2, 2, 0xffffffff) == 0


def under_reference(pixel, underlay):
    """Premultiplied ARGB pixel over a straight-alpha ARGB underlay, rounded to nearest."""
    fa, a = pixel >> 24, underlay >> 24
    channel = lambda f, u: min(255, f + round(round(u * a / 255) * (255 - fa) / 255))
    return ((fa + round(a * (255 - fa) / 255)) << 24 | channel((pixel >> 16) & 255, (underlay >> 16) & 255) << 16
            | channel((pixel >> 8) & 255, (underlay >> 8) & 255) << 8 | channel(pixel & 255, underlay & 255))


def test_fill_under_keeps_the_frame_pixels_in_front(lib):
    w, h = 5, 1
    # transparent, opaque white, stock antialiased white edge (premultiplied), transparent, the
    # stock translucent black panel
    stock = [0x00000000, 0xffffffff, 0xbe868686, 0x00000000, 0x56000000]
    pixels = (ctypes.c_uint * (w * h))(*map(frame, stock))
    lib.x70_osd_frame_begin(pixels, w, h, 0)
    assert lib.x70_osd_fill_rect_under(0, 0, 3, 1, 0xff000000) == 3
    assert lib.x70_osd_fill_rect_under(3, 0, 2, 1, 0x80000000) == 2
    lib.x70_osd_frame_end()
    assert bytes(pixels)[:4] == bytes([0xff, 0, 0, 0])      # transparent pixel: the opaque black band
    assert pixels[1] == frame(0xffffffff)                   # opaque stock pixel stays
    # a premultiplied edge keeps its own color and gains only the band behind it
    assert pixels[2] == frame(under_reference(0xbe868686, 0xff000000)) == frame(0xff868686)
    assert pixels[3] == frame(0x80000000)                   # half band
    assert pixels[4] == frame(under_reference(0x56000000, 0x80000000))


def test_fill_under_repeated_on_the_same_frame_leaves_it_as_the_first_did(lib):
    """The X-T4 draws every pass into a surface stock does not clear (lib/menu/screen-overlays)."""
    pixels = (ctypes.c_uint * 3)(frame(0), frame(0xffffffff), frame(0))
    lib.x70_osd_frame_begin(pixels, 3, 1, 0)
    for _ in range(5):
        assert lib.x70_osd_fill_rect_under(0, 0, 3, 1, 0xc0ffffff) == 3
    lib.x70_osd_fill_rect_under(2, 0, 1, 1, 0xc0ffffff)     # a second line crossing the first
    lib.x70_osd_frame_end()
    assert list(pixels) == [frame(0xc0c0c0c0), frame(0xffffffff), frame(0xc0c0c0c0)]


def test_a_frame_layout_stretches_positions_rectangles_and_images(lib):
    """The X-T3 viewfinder shows its menus as the 720x480 rear screen layout stretched to 1280x960:
    16/9 across, 2 down. Here an 18x4 layout over a 32x8 frame stretches the same way."""
    w, h = 32, 8
    pixels = (ctypes.c_uint * (w * h))()
    lib.x70_osd_blit_stock_order.restype = ctypes.c_uint
    lib.x70_osd_blit_stock_order.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_uint, ctypes.c_uint]
    lib.x70_osd_frame_begin(pixels, w, h, 1)
    assert (lib.x70_osd_frame_layout_width(), lib.x70_osd_frame_layout_height()) == (w, h)
    lib.x70_osd_frame_layout(18, 4)
    assert (lib.x70_osd_frame_layout_width(), lib.x70_osd_frame_layout_height()) == (18, 4)
    a, b = frame(0xff112233), frame(0xff445566)
    image = (ctypes.c_uint * 2)(a, b)
    assert lib.x70_osd_blit_stock_order(1, 1, image, 2, 1) == 4 * 2    # layout columns 1..2, row 1
    assert lib.x70_osd_fill_rect(9, 3, 9, 1, 0xff778899) == 16 * 2     # the right half of the last row
    lib.x70_osd_frame_end()
    assert (lib.x70_osd_frame_layout_width(), lib.x70_osd_frame_layout_height()) == (0, 0)
    rows = [[pixels[y * w + x] for x in range(w)] for y in range(h)]
    assert rows[2][:7] == [0, 0, a, a, b, b, 0] and rows[3][:7] == rows[2][:7]
    assert rows[1] == rows[4] == [0] * w
    assert rows[6] == rows[7] == [0] * 16 + [frame(0xff778899)] * 16
    # a frame begun again has no layout of its own: positions are frame pixels
    lib.x70_osd_frame_begin(pixels, w, h, 1)
    assert (lib.x70_osd_frame_layout_width(), lib.x70_osd_frame_layout_height()) == (w, h)
    assert lib.x70_osd_fill_rect(0, 0, 1, 1, 0xffffffff) == 1
    lib.x70_osd_frame_end()


def test_padded_rows_and_dirty_rows(lib):
    """A surface whose rows are padded beyond the visible width (X-T4 rear screen: 900 of 912):
    fills land at the stride, stay out of the padding, and the changed rows are reported."""
    width, stride, height = 3, 5, 4
    pixels = (ctypes.c_uint * (stride * height))(*([0] * (stride * height)))
    top, bottom = ctypes.c_int(), ctypes.c_int()
    lib.x70_osd_frame_begin(pixels, width, height, 0)
    lib.x70_osd_frame_stride(stride)
    lib.x70_osd_frame_dirty_rows(ctypes.byref(top), ctypes.byref(bottom))
    assert top.value >= bottom.value
    assert lib.x70_osd_fill_rect(0, 1, 9, 2, 0xffffffff) == width * 2
    lib.x70_osd_frame_dirty_rows(ctypes.byref(top), ctypes.byref(bottom))
    lib.x70_osd_frame_end()
    assert (top.value, bottom.value) == (1, 3)
    filled = [i for i, word in enumerate(pixels) if word]
    assert filled == [row * stride + column for row in (1, 2) for column in range(width)]


def test_dirty_rect_bounds_fills_and_images(lib):
    """The changed rectangle covers every clipped fill and image of the frame, and starts empty."""
    width, height = 10, 8
    pixels = (ctypes.c_uint * (width * height))()
    rect = [ctypes.c_int() for _ in range(4)]
    def dirty():
        lib.x70_osd_frame_dirty_rect(*[ctypes.byref(v) for v in rect])
        return tuple(v.value for v in rect)
    lib.x70_osd_frame_begin(pixels, width, height, 0)
    left, top, right, bottom = dirty()
    assert top >= bottom
    lib.x70_osd_fill_rect(2, 1, 3, 2, 0xffffffff)
    assert dirty() == (2, 1, 5, 3)
    image = (ctypes.c_uint * 4)(0xff000000, 0xff000000, 0xff000000, 0xff000000)
    lib.x70_osd_blit(8, 5, image, 2, 2)
    assert dirty() == (2, 1, 10, 7)
    lib.x70_osd_fill_rect(-3, 6, 4, 9, 0xffffffff)
    assert dirty() == (0, 1, 10, 8)
    lib.x70_osd_frame_end()


def test_a_stride_narrower_than_the_frame_is_ignored(lib):
    pixels = (ctypes.c_uint * 4)(0, 0, 0, 0)
    lib.x70_osd_frame_begin(pixels, 2, 2, 0)
    lib.x70_osd_frame_stride(1)
    assert lib.x70_osd_fill_rect(0, 1, 2, 1, 0xffffffff) == 2
    lib.x70_osd_frame_end()
    assert list(pixels)[2:] != [0, 0] and list(pixels)[:2] == [0, 0]


def test_a_window_holds_only_its_rectangle_of_the_frame(lib):
    """x70_osd_frame_window (X-T4 live view: the identity drawn for PIC0): positions stay frame
    coordinates, drawing is clipped to the window and lands in its own buffer, rows window-width
    apart, and the dirty rectangle is in frame coordinates."""
    frame_pixels = (ctypes.c_uint * 1)()
    width, height = 4, 3
    window = (ctypes.c_uint * (width * height))()
    rect = [ctypes.c_int() for _ in range(4)]
    lib.x70_osd_frame_begin(frame_pixels, 900, 600, 0)
    lib.x70_osd_frame_window(window, 10, 20, width, height)
    lib.x70_osd_frame_stride(912)
    assert lib.x70_osd_fill_rect(11, 21, 2, 1, 0xffffffff) == 2
    assert lib.x70_osd_fill_rect(0, 0, 100, 100, 0xff0000ff) == width * height
    image = (ctypes.c_uint * 2)(0xffff0000, 0xffff0000)
    assert lib.x70_osd_blit(13, 22, image, 2, 1) == 1
    assert lib.x70_osd_fill_rect(500, 300, 5, 5, 0xffffffff) == 0
    lib.x70_osd_frame_dirty_rect(*[ctypes.byref(v) for v in rect])
    lib.x70_osd_frame_end()
    assert tuple(v.value for v in rect) == (10, 20, 14, 23)
    assert frame_pixels[0] == 0
    blue, red = frame(0xff0000ff), frame(0xffff0000)
    assert list(window) == [blue] * 4 + [blue] * 4 + [blue, blue, blue, red]


def test_a_window_outside_the_frame_is_ignored(lib):
    pixels = (ctypes.c_uint * 4)()
    window = (ctypes.c_uint * 4)()
    lib.x70_osd_frame_begin(pixels, 2, 2, 0)
    lib.x70_osd_frame_window(window, 1, 1, 2, 2)
    assert lib.x70_osd_fill_rect(0, 0, 2, 2, 0xffffffff) == 4
    lib.x70_osd_frame_end()
    assert all(pixels) and not any(window)


def test_dirty_row_bits_skip_the_rows_between_shapes(lib):
    """Two separate fills mark only their own rows (the hull rectangle spans the gap), and a new frame starts clean."""
    width, height = 4, 70
    pixels = (ctypes.c_uint * (width * height))()
    lib.x70_osd_frame_begin(pixels, width, height, 0)
    assert not any(lib.x70_osd_frame_row_dirty(row) for row in range(-1, 80))
    lib.x70_osd_fill_rect(0, 1, 4, 2, 0xff000000)
    lib.x70_osd_fill_rect(0, 64, 4, 3, 0xff000000)
    dirty = [row for row in range(-1, 1100) if lib.x70_osd_frame_row_dirty(row)]
    lib.x70_osd_frame_end()
    assert dirty == [1, 2, 64, 65, 66]
    lib.x70_osd_frame_begin(pixels, width, height, 0)
    assert not any(lib.x70_osd_frame_row_dirty(row) for row in range(0, 80))
    lib.x70_osd_frame_end()
