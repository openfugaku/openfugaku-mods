"""The date stamp renderer (stamp.c) compiled for the host, used by the host
tests, the review sheets and the walkthroughs' expected pixels. The firmware
build links the same source."""
from pathlib import Path
import ctypes

import numpy as np
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[4]
SOURCE = Path('decomp/mods/date-stamp/stamp.c')
FLAGS = ('-O2', '-Wall', '-Werror', '-fPIC', '-Idecomp/mods/lib/seven-segment/include')
STYLES = ('ORANGE LED', 'WHITE', 'YELLOW')
FORMATS = ('YMD', 'DMY', 'MDY', 'TIME')
CORNERS = ('RIGHT', 'LEFT')


class Clock(ctypes.Structure):
    _fields_ = [(name, ctypes.c_ubyte) for name in ('year', 'month', 'day', 'hour', 'minute')]


class Target(ctypes.Structure):
    _fields_ = [('base', ctypes.c_void_p), ('pitch', ctypes.c_uint), ('width', ctypes.c_uint),
                ('height', ctypes.c_uint), ('inset_left', ctypes.c_uint), ('inset_right', ctypes.c_uint),
                ('inset_bottom', ctypes.c_uint)]


class Box(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint) for name in ('x', 'y', 'width', 'height')]


_library = None


def library():
    global _library
    if _library is None:
        renderer = HostObject(SOURCE, FLAGS, (ROOT/'decomp/mods/lib/color/include',), optional_warnings=False)
        output = HostBuilder(ROOT, cc='cc').build_library(HostLink('date-stamp-renderer', (renderer,), FLAGS))
        _library = ctypes.CDLL(str(output))
        _library.stamp_text.argtypes = [ctypes.c_char_p, ctypes.c_uint, ctypes.POINTER(Clock)]
        _library.stamp_text.restype = ctypes.c_uint
        _library.stamp_draw.argtypes = [ctypes.POINTER(Target), ctypes.c_char_p, ctypes.c_uint, ctypes.c_uint,
                                        ctypes.POINTER(Box)]
        _library.stamp_draw.restype = ctypes.c_int
        _library.stamp_draw_on.argtypes = [ctypes.POINTER(Target), ctypes.c_char_p, ctypes.c_uint, ctypes.c_uint,
                                           ctypes.c_int, ctypes.POINTER(Box)]
        _library.stamp_draw_on.restype = ctypes.c_int
        _library.stamp_draw_unit.argtypes = [ctypes.POINTER(Target), ctypes.c_uint, ctypes.c_char_p,
                                             ctypes.c_uint, ctypes.c_uint, ctypes.c_int,
                                             ctypes.c_uint, ctypes.POINTER(Box)]
        _library.stamp_draw_unit.restype = ctypes.c_int
    return _library


def text(fmt, year=25, month=11, day=6, hour=21, minute=7):
    out = ctypes.create_string_buffer(16)
    n = library().stamp_text(out, FORMATS.index(fmt), ctypes.byref(Clock(year, month, day, hour, minute)))
    return out.raw[:n].decode()


def flat_plane(width, height, y=96, cb=128, cr=128):
    plane = np.empty((height, width * 2), np.uint8)
    plane[:, 0::4] = y
    plane[:, 1::4] = y
    plane[:, 2::4] = cb
    plane[:, 3::4] = cr
    return plane


def from_ycc(y, cb, cr):
    """An 8-bit packed plane from full-resolution Y and half-width Cb, Cr (height x width/2)."""
    height, width = y.shape
    plane = np.empty((height, width * 2), np.uint8)
    plane[:, 0::4] = y[:, 0::2]
    plane[:, 1::4] = y[:, 1::2]
    plane[:, 2::4] = cb
    plane[:, 3::4] = cr
    return plane


def draw(plane, text, style='ORANGE LED', corner='RIGHT', negative=False, insets=(0, 0, 0)):
    """Draws into plane (height x width*2 bytes, modified in place); returns
    (status, box). negative draws the inks a color negative has (stamp_draw_on);
    insets are the pixels a film border owns at the left, right and bottom."""
    height, pitch = plane.shape
    assert plane.flags.c_contiguous
    box = Box()
    target = ctypes.byref(Target(plane.ctypes.data, pitch, pitch // 2, height, *insets))
    status = library().stamp_draw_on(target, text.encode(), STYLES.index(style), CORNERS.index(corner),
                                     negative, ctypes.byref(box))
    return status, (box.x, box.y, box.width, box.height)


def to_rgb(plane):
    """Full-resolution RGB (JFIF) of a packed plane, chroma repeated across each pair."""
    height, pitch = plane.shape
    y = np.empty((height, pitch // 2), np.float64)
    y[:, 0::2] = plane[:, 0::4]
    y[:, 1::2] = plane[:, 1::4]
    cb = np.repeat(plane[:, 2::4].astype(np.float64), 2, axis=1) - 128
    cr = np.repeat(plane[:, 3::4].astype(np.float64), 2, axis=1) - 128
    rgb = np.stack([y + 1.402*cr, y - 0.344136*cb - 0.714136*cr, y + 1.772*cb], axis=-1)
    return np.clip(np.rint(rgb), 0, 255).astype(np.uint8)
