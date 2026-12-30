"""Compile lib/film-negative for the host and negate packed rasters.

This checks the C arithmetic, not ARM execution, cache behavior or timing.
"""
import ctypes as ct
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
ROOT = HERE.parents[4]
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

U32 = ct.c_uint


def build():
    """The arm32 build's form: the tables linked lz4 (packed.c) and unpacked into a block the caller holds."""
    flags = ('-fPIC', '-O2', '-fno-strict-aliasing', '-Wall', '-Wextra', '-Werror')
    lz4 = LIB.parent/'lz4'
    includes = (LIB/'include', LIB.parents[1]/'include', lz4/'include', lz4)
    objects = tuple(HostObject(LIB/name, flags, includes, optional_warnings=False)
                    for name in ('negative.c', 'packed.c'))
    packed = LIB.parent/'still-passes/exr2/negative-tables'
    objects += tuple(HostObject(packed/name, flags, (*includes, packed/'include'), optional_warnings=False)
                     for name in ('unpack.c', 'packed.generated.c'))
    objects += (HostObject(lz4/'encoder.c', ('-fPIC', '-O2'), includes, optional_warnings=False),)
    library = HostBuilder(ROOT, cc='cc').build_library(HostLink('film_negative_packed', objects))
    dll = ct.CDLL(str(library))
    dll.tables = ct.create_string_buffer(3*720*8 + 2*256*16)    # struct FM_Negative_tables, 64-bit pointers
    assert dll.FM_StillBorderUnpackNegative(dll.tables) == 0
    chroma = ct.addressof(dll.tables) + 3*720*8
    dll.chroma = chroma
    dll.FM_Negative_word.argtypes = [ct.c_void_p, U32]
    dll.FM_Negative_word.restype = U32
    dll.FM_Negative_rows.argtypes = [ct.c_void_p, ct.c_void_p, U32, U32, U32]
    dll.FM_Negative_rows.restype = None
    return dll


def negate(dll, packed, padding=0, offset=0):
    """Negate a copy of `packed` (h, pairs, 4) in a buffer whose row padding
    and surroundings are 0xa7. Returns (result, whole buffer)."""
    h, pairs, _ = packed.shape
    stride = pairs*4+padding
    buffer = np.full(offset+h*stride+64, 0xa7, np.uint8)
    rows = buffer[offset:offset+h*stride].reshape(h, stride)
    rows[:, :pairs*4] = packed.reshape(h, pairs*4)
    dll.FM_Negative_rows(dll.chroma, buffer.ctypes.data+offset, pairs, h, stride)
    return rows[:, :pairs*4].reshape(packed.shape).copy(), buffer
