"""lib/osd-raster on the X-Processor 4: decode and blend on the host, with the library's own sources
and FujiMod's RLE decoder, against a reference render of the same brand and glyph images."""
import ctypes
import json
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import pytest

XP4 = Path(__file__).resolve().parents[1]
LIB = XP4.parent
MODS = LIB.parents[1]
IMAGE = LIB.parent / 'osd-image'
FUJIMOD = MODS / 'fujimod'
from decomp.tools.modassets import load_png  # noqa: E402
pytestmark = pytest.mark.skipif(shutil.which('gcc') is None, reason='needs a host C compiler')

W, H = 200, 60


class Raster(ctypes.Structure):
    _fields_ = [('draw', ctypes.c_void_p), ('data', ctypes.c_void_p)]


@pytest.fixture(scope='module')
def lib(tmp_path_factory):
    out = tmp_path_factory.mktemp('raster')
    stub = out / 'x70mod.h'
    stub.write_text('#define X70_SHARED\n#define X70_DATA_REGION_LATE(name)\n')
    (out / 'x70mod_assets.h').write_text('struct x70mod_glyph{unsigned short x,width,advance;unsigned char ch;};'
                                         'struct x70mod_image{const void*pixels;unsigned width,height,stride;};')
    target = out / 'raster.so'
    subprocess.run(['gcc', '-shared', '-fPIC', '-O2', '-Wall', '-Werror', f'-I{out}', f'-I{LIB / "include"}',
                    f'-I{IMAGE / "xp4/include"}', str(XP4 / 'raster.c'),
                    str(IMAGE / 'xp4/osd_image.c'), str(FUJIMOD / 'rle.c'), '-o', str(target)], check=True)
    lib = ctypes.CDLL(str(target))
    lib.x70_osd_raster_in_group.restype = ctypes.c_int
    lib.x70_osd_raster_in_group.argtypes = [ctypes.c_uint, ctypes.c_int, ctypes.c_int, ctypes.POINTER(Raster),
                                            ctypes.c_uint, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint]
    lib.x70_osd_frame_begin.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint]
    return lib


def stock_word(argb):
    """ARGB -> the stock OSD pixel order of the descriptors: bytes A,B,G,R."""
    return (argb >> 24) | (argb & 255) << 8 | (argb >> 8 & 255) << 16 | (argb >> 16 & 255) << 24


def argb_word(stock):
    return (stock & 255) << 24 | (stock >> 24) << 16 | (stock >> 16 & 255) << 8 | (stock >> 8 & 255)


def encode(pixels):
    """FujiMod's five-byte runs (gen_rle_assets.py encode) of ARGB pixels in stock order."""
    result = bytearray()
    for pixel in pixels:
        raw = struct.pack('<I', stock_word(pixel))
        if result and result[-4:] == raw and result[-5] < 255:
            result[-5] += 1
        else:
            result.extend(b'\1' + raw)
    return bytes(result)


def argb(word):
    """A frame or stock-order word (bytes A,B,G,R) as ARGB."""
    return (word >> 8 | word << 24) & 0xffffffff


def reference(dst, src):
    a = src >> 24
    channel = lambda d, s: (s * a + d * (255 - a) + 127) // 255
    return ((a + ((dst >> 24) * (255 - a) + 127) // 255) << 24 | channel((dst >> 16) & 255, (src >> 16) & 255) << 16
            | channel((dst >> 8) & 255, (src >> 8) & 255) << 8 | channel(dst & 255, src & 255))


def brand_pixels(width, height):
    pixels = []
    for row in range(height):
        for column in range(width):
            alpha = (column * 7 + row * 13) % 256
            pixels.append(alpha << 24 | (column * 5 & 255) << 16 | (row * 9 & 255) << 8 | 0x40)
    return pixels


def make_raster(lib, pixels):
    data = encode(pixels)
    buffer = ctypes.create_string_buffer(data, len(data))
    draw = ctypes.cast(ctypes.CDLL(lib._name).fujimod_decode_rle, ctypes.c_void_p)
    return Raster(draw, ctypes.cast(buffer, ctypes.c_void_p).value), buffer


def render(lib, frame, x, y, pixels, width, height):
    raster, keep = make_raster(lib, pixels)
    result = lib.x70_osd_raster_in_group(1, x, y, ctypes.byref(raster), width, height, width, height)
    del keep
    return result


def expected(frame, x, y, pixels, width, height):
    out = list(frame)
    for row in range(height):
        for column in range(width):
            if 0 <= x + column < W and 0 <= y + row < H:
                i = (y + row) * W + x + column
                # frame words are stock-order words: rotate to ARGB and back
                out[i] = stock_word(reference(argb(out[i]), pixels[row * width + column]))
    return out


def test_decode_and_blend_match_the_reference(lib):
    base = [0xff000000 | (i * 2654435761 & 0xffffff) for i in range(W * H)]
    frame = (ctypes.c_uint * (W * H))(*base)
    lib.x70_osd_frame_begin(frame, W, H, 0)
    pixels = brand_pixels(110, 28)
    assert render(lib, frame, 5, 14, pixels, 110, 28) == 1
    want = expected(base, 5, 14, pixels, 110, 28)
    assert list(frame) == want


def test_clipping_at_every_edge(lib):
    for x, y in ((-30, -10), (150, 40), (-200, 5), (5, 100), (199, 59)):
        base = [0xff303030] * (W * H)
        frame = (ctypes.c_uint * (W * H))(*base)
        lib.x70_osd_frame_begin(frame, W, H, 0)
        pixels = brand_pixels(40, 20)
        result = render(lib, frame, x, y, pixels, 40, 20)
        assert list(frame) == expected(base, x, y, pixels, 40, 20), (x, y)
        assert result == (1 if x + 40 > 0 and y + 20 > 0 and x < W and y < H else 0)


def test_scratch_is_reused_between_images(lib):
    base = [0xff202020] * (W * H)
    frame = (ctypes.c_uint * (W * H))(*base)
    lib.x70_osd_frame_begin(frame, W, H, 0)
    big, small = brand_pixels(110, 28), brand_pixels(7, 18)
    assert render(lib, frame, 0, 0, big, 110, 28) == 1
    assert render(lib, frame, 120, 30, small, 7, 18) == 1
    assert list(frame) == expected(expected(base, 0, 0, big, 110, 28), 120, 30, small, 7, 18)


def test_refusals(lib):
    frame = (ctypes.c_uint * (W * H))()
    raster, keep = make_raster(lib, brand_pixels(4, 4))
    call = lambda w, h, dw, dh: lib.x70_osd_raster_in_group(1, 0, 0, ctypes.byref(raster), w, h, dw, dh)
    lib.x70_osd_frame_end()
    assert call(4, 4, 4, 4) == 0                                 # outside a frame
    lib.x70_osd_frame_begin(frame, W, H, 0)
    assert call(0, 4, 4, 4) == -1 and call(4, 0, 4, 4) == -1
    assert call(4, 4, 8, 8) == -1                                # no scaling
    assert call(110, 29, 110, 29) == -1                          # beyond the scratch
    assert lib.x70_osd_raster_in_group(1, 0, 0, None, 4, 4, 4, 4) == -1
    assert call(4, 4, 4, 4) == 1
    assert list(frame) == expected([0] * (W * H), 0, 0, brand_pixels(4, 4), 4, 4)
    del keep


def test_real_brand_and_glyph_images_blend_like_the_reference(lib):
    """FujiMod's brand.png and every glyph of glyphs.png, through the generator's RLE, over a pattern."""
    width, height, raw = load_png(FUJIMOD / 'assets/brand.png', (255, 255, 255, None))
    images = [(width, height, [argb_word(w) for w in struct.unpack(f'<{width * height}I', raw)])]
    stride, sheet_height, sheet = load_png(FUJIMOD / 'assets/glyphs.png', (255, 255, 255, None))
    for glyph in json.loads((FUJIMOD / 'assets/glyphs.json').read_text())['glyphs']:
        gw = glyph['width']
        rows = b''.join(sheet[4 * (y * stride + glyph['x']):4 * (y * stride + glyph['x'] + gw)] for y in range(sheet_height))
        images.append((gw, sheet_height, [argb_word(w) for w in struct.unpack(f'<{gw * sheet_height}I', rows)]))
    for width, height, pixels in images:
        base = [0xff000000 | (i * 2654435761 & 0xffffff) for i in range(W * H)]
        frame = (ctypes.c_uint * (W * H))(*base)
        lib.x70_osd_frame_begin(frame, W, H, 0)
        assert render(lib, frame, 5, 14, pixels, width, height) == 1
        assert list(frame) == expected(base, 5, 14, pixels, width, height)
