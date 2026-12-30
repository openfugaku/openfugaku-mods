"""Compile the real C of lib/smooth-skin for the host and drive it with ctypes
(C arithmetic only, not ARM execution, caches or timing)."""
import ctypes as ct
from pathlib import Path

import numpy as np

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

MAX_WIDTH = 4896                # the header's default (EXR II)
CHUNK = 128


def layout(max_width):
    """struct x70_smooth_skin_scratch of a build for this widest picture."""
    quarter = (max_width // 2 + 1) // 2

    class Scratch(ct.Structure):
        _fields_ = [('q', (ct.c_ushort*(quarter + 4))*8), ('spread', (ct.c_ushort*quarter)*4),
                    ('b48', (ct.c_uint*quarter)*4), ('square', (ct.c_uint*(quarter + 2))*4),
                    ('d', (ct.c_int*(quarter + 2))*4), ('fine', (ct.c_ubyte*quarter)*4),
                    ('vd', ct.c_int*(CHUNK + 2)), ('vq', ct.c_int*(CHUNK + 2)),
                    ('w', ct.c_uint*(CHUNK + 2)), ('v3', ct.c_ushort*(CHUNK + 4)), ('v5', ct.c_ushort*(CHUNK + 4))]
    return Scratch


Scratch = layout(MAX_WIDTH)


class Band(ct.Structure):
    _fields_ = [('data', ct.POINTER(ct.c_ubyte)), ('width', ct.c_uint), ('height', ct.c_uint), ('stride', ct.c_uint),
                ('y', ct.c_uint), ('last', ct.c_uint), ('quarters', ct.c_uint), ('q_next', ct.c_uint),
                ('band_next', ct.c_uint), ('d_next', ct.c_uint),
                ('edge', ct.POINTER(ct.c_ubyte)), ('edge_stride', ct.c_uint), ('edge_first', ct.c_uint),
                ('edge_rows', ct.c_uint),
                ('scratch', ct.c_void_p), ('cut', ct.c_ubyte*256)]


def build(max_width=MAX_WIDTH):
    """The library for pictures up to max_width; `dll.Scratch` is its working memory."""
    flags = ('-fPIC', '-O2', '-Wall', '-Wextra', '-Werror', f'-DX70_SMOOTH_SKIN_MAX_WIDTH={max_width}u')
    obj = HostObject(LIB/'smooth_skin.c', flags, (LIB/'include',), optional_warnings=False)
    dll = ct.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('smooth_skin', (obj,)))))
    dll.x70_smooth_skin_apply.argtypes = [ct.POINTER(ct.c_ubyte), ct.c_uint, ct.c_uint, ct.c_uint, ct.c_int,
                                          ct.c_void_p]
    dll.x70_smooth_skin_start.argtypes = [ct.POINTER(Band), ct.POINTER(ct.c_ubyte), ct.c_uint, ct.c_uint, ct.c_uint,
                                          ct.c_int, ct.c_uint, ct.c_uint, ct.POINTER(ct.c_ubyte), ct.c_uint, ct.c_uint,
                                          ct.c_uint, ct.c_void_p]
    dll.x70_smooth_skin_rows.argtypes = [ct.POINTER(Band)]
    dll.Scratch = layout(max_width)
    return dll


def apply_split(dll, packed, level, split):
    """Two bands as the camera runs them: the edge copied first, the lower band started, then the upper band and the
    lower band's calls interleaved, so each reads the other's written rows where it may."""
    height, pairs, _ = packed.shape
    width, stride = pairs*2, pairs*4
    raster = np.ascontiguousarray(packed.reshape(height, stride)).copy()
    data = raster.ctypes.data_as(ct.POINTER(ct.c_ubyte))
    rows = min(EDGE_ROWS, height - split)
    edge = np.ascontiguousarray(raster[split:split + max(rows, 1)]).copy()
    edge_p = edge.ctypes.data_as(ct.POINTER(ct.c_ubyte))
    top, bottom, scratch = Band(), Band(), (dll.Scratch(), dll.Scratch())
    assert dll.x70_smooth_skin_start(ct.byref(bottom), data, width, height, stride, level, split, height, None, 0, 0, 0,
                                     ct.byref(scratch[1])) == 0
    assert dll.x70_smooth_skin_start(ct.byref(top), data, width, height, stride, level, 0, split, edge_p, stride, split, rows,
                                     ct.byref(scratch[0])) == 0
    while bottom.y < bottom.last or top.y < top.last:
        dll.x70_smooth_skin_rows(ct.byref(bottom))
        dll.x70_smooth_skin_rows(ct.byref(top))
    return raster.reshape(packed.shape)


EDGE_ROWS = 19


def gains(dll):
    """The C's (2, 3, 64) table."""
    return np.ctypeslib.as_array(((ct.c_ubyte*64)*3*2).in_dll(dll, 'x70_smooth_skin_gains')).astype(np.int64)


def apply(dll, packed, level, padding=0):
    """Runs the C on a copy of packed (height, pairs, 4); guard bytes after each row must survive."""
    height, pairs, _ = packed.shape
    stride = pairs*4 + padding
    raster = np.full(height*stride + 64, 0xa7, np.uint8)
    rows = raster[:height*stride].reshape(height, stride)
    rows[:, :pairs*4] = packed.reshape(height, -1)
    status = dll.x70_smooth_skin_apply(raster.ctypes.data_as(ct.POINTER(ct.c_ubyte)), pairs*2, height, stride,
                                       level, ct.byref(dll.Scratch()))
    assert np.all(rows[:, pairs*4:] == 0xa7) and np.all(raster[height*stride:] == 0xa7)
    return status, rows[:, :pairs*4].reshape(packed.shape).copy()
