"""Compile lib/film-border for the host and draw frames on packed rasters.

This checks the C geometry and pixels, not ARM execution, cache behavior or
camera timing.
"""
import ctypes as ct
from functools import cache
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
ROOT = HERE.parents[4]
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

U32 = ct.c_uint

NEGATIVE, SLIDE, INSTANT, THIN, CONVERSION = range(5)
STYLE_NAMES = ('negative', 'slide', 'instant', 'thin', 'conversion')
ARROW = '\x01'
ITEM = '|'

# RGB of each full-range BT.601 word in border.c, for the tests.
RGB = {
    'negative': dict(ground=(78, 38, 14), ink=(236, 158, 52), hole=(238, 230, 214)),
    'slide': dict(ground=(8, 8, 8), ink=(236, 236, 230), hole=(232, 232, 226)),
    'instant': dict(ground=(244, 242, 234)),
    'thin': dict(ground=(6, 6, 6)),
    'conversion': dict(ground=(0, 0, 0), ink=(250, 240, 215), hole=(0, 0, 0)),
}

FIELDS = ('style width height top bottom left right holes hole_w hole_h hole_pitch hole_x hole_y '
          'hole_radius hole_count text_scale text_x text_top text_bottom text_limit '
          'ground ink hole_color bleed ink_alpha barcode barcode_x barcode_y barcode_unit barcode_bars smooth_h text_gap').split()


class Layout(ct.Structure):
    _fields_ = [(f, U32) for f in FIELDS]


class Font(ct.Structure):
    _fields_ = [(f, ct.c_void_p) for f in ('cols', 'offsets', 'data')] + [('packed', U32)]


class Raster(ct.Structure):
    _fields_ = [('data', ct.c_void_p), ('width', U32), ('height', U32), ('stride', U32), ('font', ct.c_void_p)]

    def __init__(self, library, data, width, height, stride):
        super().__init__(data, width, height, stride, ct.addressof(library.font))


@cache
def build(*, indexed_font=False):
    """The library, built on first use. Call it where a frame is drawn or laid out, not at import:
    a build waits for a CPU slot, and planning a run imports every guide."""
    flags = ('-fPIC', '-O2', '-fno-strict-aliasing', '-Wall', '-Wextra', '-Werror')
    includes = (LIB/'include', LIB/'print/include', LIB.parent/'color/include')
    sources = ('border.c', 'font.c', 'film_name.c', 'smooth.c')
    sources += ('print/edge_font.generated.c' if indexed_font else 'print/tests/font_smooth.generated.c',)
    objects = tuple(HostObject(LIB/name, flags, includes, optional_warnings=False)
                    for name in sources)
    name = 'film_border_indexed' if indexed_font else 'film_border'
    library = HostBuilder(ROOT, cc='cc').build_library(HostLink(name, objects))
    dll = ct.CDLL(str(library))
    dll.font = Font.in_dll(dll, 'FM_Border_edge_font') if indexed_font else Font(*(
        ct.addressof(ct.c_char.in_dll(dll, f'FM_Border_smooth_{part}')) for part in ('cols', 'offset', 'data')), 0)
    dll.FM_Border_layout.argtypes = [U32, U32, U32, ct.POINTER(Layout)]
    dll.FM_Border_layout.restype = ct.c_int
    dll.FM_Border_draw.argtypes = [ct.POINTER(Raster), ct.POINTER(Layout), ct.c_char_p, ct.c_char_p]
    dll.FM_Border_draw.restype = ct.c_int
    dll.FM_Border_film_base.argtypes = [ct.c_char_p, ct.c_char_p, U32]
    dll.FM_Border_film_base.restype = U32
    dll.FM_Border_smooth_text.argtypes = [
        ct.POINTER(Raster), ct.c_int, ct.c_int, ct.c_char_p,
        U32, ct.c_int, U32, U32,
    ]
    dll.FM_Border_smooth_text.restype = None
    return dll


def rgb_to_ycc(rgb):
    r, g, b = (np.asarray(rgb, np.float64)[..., i] for i in range(3))
    y = .299*r+.587*g+.114*b
    cb = 128+(-.168736*r-.331264*g+.5*b)
    cr = 128+(.5*r-.418688*g-.081312*b)
    return np.clip(np.rint(np.stack([y, cb, cr], -1)), 0, 255).astype(np.uint8)


def pack(rgb):
    """RGB (h, w, 3) uint8 -> (h, w/2, 4) Y0 Y1 Cb Cr; chroma of the pair's left pixel."""
    ycc = rgb_to_ycc(rgb)
    out = np.empty((rgb.shape[0], rgb.shape[1]//2, 4), np.uint8)
    out[..., 0] = ycc[:, 0::2, 0]
    out[..., 1] = ycc[:, 1::2, 0]
    out[..., 2] = ycc[:, 0::2, 1]
    out[..., 3] = ycc[:, 0::2, 2]
    return out


def unpack(packed):
    h, pairs, _ = packed.shape
    y = np.empty((h, pairs*2), np.float64)
    y[:, 0::2], y[:, 1::2] = packed[..., 0], packed[..., 1]
    cb = np.repeat(packed[..., 2].astype(np.float64)-128, 2, axis=1)
    cr = np.repeat(packed[..., 3].astype(np.float64)-128, 2, axis=1)
    rgb = np.stack([y+1.402*cr, y-.344136*cb-.714136*cr, y+1.772*cb], -1)
    return np.clip(np.rint(rgb), 0, 255).astype(np.uint8)


def word(rgb):
    y, cb, cr = rgb_to_ycc(rgb)
    return int(y) | int(y) << 8 | int(cb) << 16 | int(cr) << 24


def layout(dll, style, width, height):
    out = Layout()
    status = dll.FM_Border_layout(style, width, height, ct.byref(out))
    return status, out


def draw(dll, packed, style, top_text=None, bottom_text=None, padding=0, offset=0, barcode=0):
    """Draw on a copy of `packed`; the buffer around the raster is 0xa7. Returns
    (packed result, layout, whole buffer, status)."""
    h, pairs, _ = packed.shape
    width, stride = pairs*2, pairs*4+padding
    status, lay = layout(dll, style, width, h)
    assert status == 0, status
    buffer = np.full(offset+h*stride+64, 0xa7, np.uint8)
    rows = buffer[offset:offset+h*stride].reshape(h, stride)
    rows[:, :pairs*4] = packed.reshape(h, pairs*4)
    lay.barcode = barcode
    raster = Raster(dll, buffer.ctypes.data+offset, width, h, stride)
    status = dll.FM_Border_draw(ct.byref(raster), ct.byref(lay),
                                 top_text.encode('latin-1') if top_text is not None else None,
                                 bottom_text.encode('latin-1') if bottom_text is not None else None)
    return rows[:, :pairs*4].reshape(packed.shape).copy(), lay, buffer, status
