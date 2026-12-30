"""Compile the real integer C of lib/light-leaks for the host and drive it.

This checks the C arithmetic, not ARM execution, cache behavior or camera
timing."""
import ctypes as ct
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
ROOT = HERE.parents[4]
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

U32, U8 = ct.c_uint, ct.c_ubyte
CELL, STEPS, SIDE_MAX = 64, 512, 16384
OFF, SUBTLE, STRONG = range(3)
WARM, RED, RAINBOW = range(3)
LEVELS = ('OFF', 'SUBTLE', 'STRONG')
COLORS = ('WARM', 'RED', 'RAINBOW')


class Blob(ct.Structure):
    _fields_ = [('center_x', ct.c_int), ('center_y', ct.c_int), ('inverse_x', U32),
                ('inverse_y', U32), ('strength', U32), ('ramp', (ct.c_short*3)*3)]


class Plan(ct.Structure):
    _fields_ = [('level', U32), ('color', U32), ('expired', U32), ('blobs', U32),
                ('blob', Blob*3), ('luma', U8*256), ('cb', U8*256), ('cr', U8*256),
                ('lift', U32), ('saturation', U32), ('cast_cb', ct.c_int), ('cast_cr', ct.c_int)]


class Glow(ct.Structure):
    _fields_ = [('u0', ct.c_int), ('du', ct.c_int), ('v0', ct.c_int), ('dv', ct.c_int),
                ('y', ct.c_ushort*STEPS), ('cb', ct.c_short*STEPS), ('cr', ct.c_short*STEPS)]


class Field(ct.Structure):
    _fields_ = [('width', U32), ('height', U32), ('glows', U32), ('glow', Glow*3)]


class Raster(ct.Structure):
    _fields_ = [('data', ct.POINTER(U8)), ('width', U32), ('height', U32), ('stride', U32)]


def build():
    flags = ('-fPIC', '-O2', '-fno-strict-aliasing', '-Wall', '-Wextra', '-Werror')
    source = HostObject(LIB/'light_leaks.c', flags, (LIB/'include', LIB.parent/'color/include'),
                        optional_warnings=False)
    library = HostBuilder(ROOT, cc='cc').build_library(HostLink('light_leaks', (source,)))
    dll = ct.CDLL(str(library))
    dll.x70_leak_plan_draw.argtypes = [ct.POINTER(Plan), U32, U32, U32, U32]
    dll.x70_leak_plan_draw.restype = None
    dll.x70_leak_plan_active.argtypes = [ct.POINTER(Plan)]
    dll.x70_leak_plan_active.restype = ct.c_int
    dll.x70_leak_field_build.argtypes = [ct.POINTER(Plan), U32, U32, ct.POINTER(Field)]
    dll.x70_leak_field_build.restype = ct.c_int
    dll.x70_leak_apply.argtypes = [ct.POINTER(Raster), ct.POINTER(Plan), ct.POINTER(Field)]
    dll.x70_leak_apply.restype = ct.c_int
    dll.x70_leak_rows.argtypes = [ct.POINTER(Plan), ct.POINTER(Field), ct.POINTER(U8), U32, U32, U32, U32]
    dll.x70_leak_rows.restype = None
    dll.x70_leak_tiles.argtypes = [ct.POINTER(Plan), ct.POINTER(Field), U32, U32]
    dll.x70_leak_tiles.restype = ct.c_int
    dll.x70_leak_span.argtypes = [ct.POINTER(Plan), ct.POINTER(Field), U32, U32, ct.POINTER(U32), ct.POINTER(U32)]
    dll.x70_leak_span.restype = None
    return dll


class Engine:
    def __init__(self, dll):
        self.dll = dll

    def plan(self, seed, level, color=WARM, expired=0):
        plan = Plan()
        self.dll.x70_leak_plan_draw(ct.byref(plan), seed, level, color, expired)
        return plan

    def apply(self, packed, plan, padding=0):
        """Apply to a packed (height, width/2, 4) array; padding bytes after each row are checked."""
        h, pairs, _ = packed.shape
        stride = pairs*4+padding
        raster = np.full(h*stride+64, 0xa7, np.uint8)
        rows = raster[:h*stride].reshape(h, stride)
        rows[:, :pairs*4] = packed.reshape(h, pairs*4)
        descriptor = Raster(raster.ctypes.data_as(ct.POINTER(U8)), pairs*2, h, stride)
        field = Field()
        tiles = self.dll.x70_leak_apply(ct.byref(descriptor), ct.byref(plan), ct.byref(field))
        assert (rows[:, pairs*4:] == 0xa7).all(), 'row padding written'
        assert (raster[h*stride:] == 0xa7).all(), 'bytes after the raster written'
        return rows[:, :pairs*4].reshape(h, pairs, 4).copy(), tiles, field

    def apply_split(self, packed, plan, splits, padding=0):
        """Apply through x70_leak_rows, the row ranges between `splits` in reverse order (as two cores might)."""
        h, pairs, _ = packed.shape
        stride = pairs*4+padding
        raster = np.full(h*stride+64, 0xa7, np.uint8)
        rows = raster[:h*stride].reshape(h, stride)
        rows[:, :pairs*4] = packed.reshape(h, pairs*4)
        field = Field()
        assert self.dll.x70_leak_field_build(ct.byref(plan), pairs*2, h, ct.byref(field)) == 0
        edges = [0, *splits, h]
        for first, end in reversed(list(zip(edges, edges[1:]))):
            self.dll.x70_leak_rows(ct.byref(plan), ct.byref(field), raster[first*stride:].ctypes.data_as(ct.POINTER(U8)),
                                   stride, pairs*2, first, end-first)
        assert (rows[:, pairs*4:] == 0xa7).all(), 'row padding written'
        assert (raster[h*stride:] == 0xa7).all(), 'bytes after the raster written'
        tiles = self.dll.x70_leak_tiles(ct.byref(plan), ct.byref(field), pairs*2, h)
        return rows[:, :pairs*4].reshape(h, pairs, 4).copy(), tiles

    def span(self, plan, width, height):
        field = Field()
        assert self.dll.x70_leak_field_build(ct.byref(plan), width, height, ct.byref(field)) == 0
        first, end = U32(), U32()
        self.dll.x70_leak_span(ct.byref(plan), ct.byref(field), width, height, ct.byref(first), ct.byref(end))
        return first.value, end.value


def pack(ycc):
    """(h, w, 3) Y, Cb, Cr uint8 -> (h, w/2, 4): Y0, Y1, Cb, Cr (chroma of the even pixel)."""
    h, w, _ = ycc.shape
    out = np.empty((h, w//2, 4), np.uint8)
    out[:, :, 0], out[:, :, 1] = ycc[:, 0::2, 0], ycc[:, 1::2, 0]
    out[:, :, 2], out[:, :, 3] = ycc[:, 0::2, 1], ycc[:, 0::2, 2]
    return out


def unpack(packed):
    """(h, w/2, 4) -> (h, w, 3), chroma repeated on the odd pixel."""
    h, pairs, _ = packed.shape
    out = np.empty((h, pairs*2, 3), np.uint8)
    out[:, 0::2, 0], out[:, 1::2, 0] = packed[:, :, 0], packed[:, :, 1]
    out[:, 0::2, 1] = out[:, 1::2, 1] = packed[:, :, 2]
    out[:, 0::2, 2] = out[:, 1::2, 2] = packed[:, :, 3]
    return out
