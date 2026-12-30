"""lib/matte/inset built for the host."""
import ctypes as ct
from pathlib import Path

import numpy as np

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

INSET = Path(__file__).resolve().parents[1]
ROOT = INSET.parents[4]
FLAGS = ('-fPIC', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', str(INSET / 'include'),
         '-I', str(INSET.parents[1] / 'capture-crop/include'))


class Rect(ct.Structure):
    """struct FM_crop_rect."""
    _fields_ = [(name, ct.c_uint32) for name in ('left', 'top', 'width', 'height')]


class Layout(ct.Structure):
    """struct FM_crop_layout."""
    _fields_ = [('picture', Rect), ('window', Rect), ('photo', Rect), ('output_height', ct.c_uint32)]


class Inset(ct.Structure):
    """struct FM_MatteInset."""
    _fields_ = [('picture', Rect), ('window', Rect), ('photo', Rect), ('filter', ct.c_void_p),
                ('up', ct.c_uint32), ('down', ct.c_uint32)]


def build(*sources):
    """The library, with `sources` that go with it."""
    objects = tuple(HostObject(source, FLAGS) for source in (INSET / 'inset.c', INSET / 'bilinear.c', *sources))
    dll = ct.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('matte_inset', objects))))
    dll.FM_Matte_insetPlan.argtypes = [Layout, ct.c_void_p, ct.POINTER(Inset)]
    dll.FM_Matte_insetPlan.restype = ct.c_bool
    dll.FM_Matte_insetScratch.argtypes = [ct.POINTER(Inset)]
    dll.FM_Matte_insetScratch.restype = ct.c_size_t
    dll.FM_Matte_inset.argtypes = [ct.c_void_p, ct.c_size_t, ct.c_size_t, Layout, ct.c_void_p, ct.c_uint8,
                                   ct.c_void_p, ct.c_size_t]
    dll.FM_Matte_inset.restype = ct.c_bool
    dll.bilinear = ct.addressof(ct.c_char.in_dll(dll, 'FM_Matte_bilinear'))
    return dll


def plan(dll, layout):
    inset = Inset()
    assert dll.FM_Matte_insetPlan(layout, dll.bilinear, ct.byref(inset)), 'the library refuses the layout'
    return inset


def matted(dll, plane, layout, luma):
    """A packed plane, (height, width / 2, 4) of Y0 Y1 Cb Cr, with its picture in a matte of `luma`."""
    out = np.ascontiguousarray(plane).copy()
    scratch = np.empty(dll.FM_Matte_insetScratch(ct.byref(plan(dll, layout))) // 8 + 1, np.uint64)
    assert dll.FM_Matte_inset(out.ctypes.data, out.nbytes, 4 * out.shape[1], layout, dll.bilinear, luma,
                              scratch.ctypes.data, scratch.nbytes)
    return out
