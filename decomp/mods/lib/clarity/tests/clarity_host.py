"""Compile the real integer C of lib/clarity for the host and drive it with
ctypes. This checks C arithmetic, not ARM execution, cache behavior or
camera timing."""
import ctypes as ct
from pathlib import Path

import numpy as np

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

CELLS = 153*102


class Shot(ct.Structure):
    _fields_ = [('width', ct.c_uint), ('height', ct.c_uint), ('shift', ct.c_uint),
                ('columns', ct.c_uint), ('rows', ct.c_uint), ('tone_base', ct.c_uint), ('quiet', ct.c_uint),
                ('table', (ct.c_byte*512)*51),
                ('gray', (ct.c_ubyte*256)*256), ('base', ct.c_ushort*CELLS), ('zoom', ct.c_uint)]


class Scratch(ct.Structure):
    _fields_ = [('plane', ct.c_ushort*CELLS), ('sums', ct.c_uint*153), ('chroma', ct.c_uint*(2*154)),
                ('terms', ct.c_ushort*256)]


def build():
    flags = ('-fPIC', '-O2', '-fno-strict-aliasing', '-Wall', '-Wextra', '-Werror')
    obj = HostObject(LIB/'clarity.c', flags, (LIB/'include',), optional_warnings=False)
    library = HostBuilder(ROOT, cc='cc').build_library(HostLink('clarity', (obj,)))
    dll = ct.CDLL(str(library))
    u8p = ct.POINTER(ct.c_ubyte)
    dll.x70_clarity_gains.argtypes = [ct.c_int, ct.POINTER(ct.c_int)]
    dll.x70_clarity_prepare.argtypes = [ct.c_int, ct.POINTER(Shot)]
    dll.x70_clarity_shift.argtypes = [ct.c_uint, ct.c_uint, ct.POINTER(ct.c_uint)]
    dll.x70_clarity_analyze.argtypes = [u8p, ct.c_uint, ct.c_uint, ct.c_uint, ct.POINTER(Shot),
                                        ct.POINTER(Scratch)]
    dll.x70_clarity_blur_radii.argtypes = [ct.c_uint, ct.c_uint, ct.c_uint, ct.POINTER(ct.c_uint)]
    dll.x70_clarity_blur_radii.restype = None
    dll.x70_clarity_picture_zoom.argtypes = [ct.c_uint, ct.c_uint, ct.c_uint]
    dll.x70_clarity_picture_zoom.restype = ct.c_uint
    dll.x70_clarity_rows.argtypes = [ct.POINTER(Shot), u8p, ct.c_uint, ct.c_uint, ct.c_uint]
    dll.x70_clarity_rows.restype = None
    return dll


class Engine:
    def __init__(self, dll):
        self.dll = dll
        self.shot, self.scratch = Shot(), Scratch()

    def gains(self, value):
        out = (ct.c_int*256)()
        status = self.dll.x70_clarity_gains(value, out)
        return status, np.array(out, np.int64)

    def shift(self, width, height):
        shift = ct.c_uint()
        return self.dll.x70_clarity_shift(width, height, ct.byref(shift)), shift.value

    def run(self, packed, value, padding=0, splits=None):
        """Analyze and apply; row ranges `splits` (list of (first, count)) run separately.
        Guard bytes around and between rows must survive. Returns (out, base B)."""
        height, pairs, _ = packed.shape
        stride = pairs*4 + padding
        raster = np.full(height*stride + 64, 0xa7, np.uint8)
        rows = raster[:height*stride].reshape(height, stride)
        rows[:, :pairs*4] = packed.reshape(height, pairs*4)
        pointer = raster.ctypes.data_as(ct.POINTER(ct.c_ubyte))
        if self.dll.x70_clarity_analyze(pointer, pairs*2, height, stride, ct.byref(self.shot),
                                        ct.byref(self.scratch)):
            raise ValueError('analyze refused')
        assert self.dll.x70_clarity_prepare(value, ct.byref(self.shot)) == 0
        for first, count in splits or [(0, height)]:
            at = ct.cast(ct.addressof(raster.ctypes.data_as(ct.POINTER(ct.c_ubyte)).contents) + first*stride,
                         ct.POINTER(ct.c_ubyte))
            self.dll.x70_clarity_rows(ct.byref(self.shot), at, count, stride, first)
        assert np.all(rows[:, pairs*4:] == 0xa7) and np.all(raster[height*stride:] == 0xa7)
        cells = self.shot.rows*self.shot.columns
        b = np.array(self.shot.base[:cells], np.int64).reshape(self.shot.rows, self.shot.columns)
        return rows[:, :pairs*4].reshape(packed.shape).copy(), b
