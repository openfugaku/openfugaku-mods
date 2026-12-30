"""tone_fx.c compiled on the host and called through ctypes (tests, samples)."""
import ctypes
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

import numpy as np

LIB = Path(__file__).resolve().parents[1]
GAIN_ENTRIES = 1024
HUES = ('RED', 'ORANGE', 'YELLOW', 'GREEN', 'CYAN', 'BLUE', 'PURPLE', 'MAGENTA')


class Settings(ctypes.Structure):
    _fields_ = [(name, ctypes.c_int) for name in
                ('vignette', 'rolloff', 'wc', 'mg', 'shadow', 'shadow_hue', 'highlight', 'highlight_hue', 'balance')]


class Tables(ctypes.Structure):
    _fields_ = [('luma', ctypes.c_ubyte * 256), ('chroma', ctypes.c_uint * 256),
                ('gain', ctypes.c_ushort * GAIN_ENTRIES), ('sums', ctypes.c_int * (4 * 511)), ('pairs', ctypes.c_uint), ('vignette', ctypes.c_uint),
                ('center_x2', ctypes.c_int), ('center_y2', ctypes.c_int),
                ('index_shift', ctypes.c_uint), ('index_scale', ctypes.c_uint)]


class Engine:
    def __init__(self):
        self.directory = tempfile.TemporaryDirectory()
        path = Path(self.directory.name) / 'libtone.so'
        subprocess.run([os.environ.get('CC') or shutil.which('cc'), '-std=c11', '-Wall', '-Wextra', '-Werror', '-O2',
                        '-shared', '-fPIC', '-I', str(LIB / 'include'), str(LIB / 'tone_fx.c'), '-o', str(path)],
                       check=True)
        self.lib = ctypes.CDLL(str(path))
        self.lib.x70_tone_prepare.restype = ctypes.c_int
        self.lib.x70_tone_active.restype = ctypes.c_int

    def close(self):
        self.directory.cleanup()

    def prepare(self, settings, mono=False, f_number=0, width=4896, height=3264):
        s = Settings(**{**dict(vignette=0, rolloff=0, wc=0, mg=0, shadow=0, shadow_hue=0, highlight=0,
                               highlight_hue=0, balance=0), **settings})
        t = Tables()
        ok = self.lib.x70_tone_prepare(ctypes.byref(s), int(mono), f_number, width, height, ctypes.byref(t))
        return ok, t

    def rows(self, tables, plane, first_row=0):
        """plane: uint32 array (rows, pairs), changed in place."""
        plane = np.ascontiguousarray(plane, dtype=np.uint32)
        rows, pairs = plane.shape
        self.lib.x70_tone_rows(ctypes.byref(tables), plane.ctypes.data_as(ctypes.c_void_p), pairs, rows,
                               pairs * 4, first_row)
        return plane

    def pairs(self, tables, words):
        words = np.ascontiguousarray(words, dtype=np.uint32)
        self.lib.x70_tone_pairs(ctypes.byref(tables), words.ctypes.data_as(ctypes.c_void_p), len(words))
        return words


def pack(y0, y1, cb, cr):
    return (np.uint32(y0) | np.uint32(y1) << 8 | np.uint32(cb) << 16 | np.uint32(cr) << 24)


def unpack(words):
    words = np.asarray(words, dtype=np.uint32)
    return words & 255, words >> 8 & 255, words >> 16 & 255, words >> 24


def rgb_to_packed(rgb):
    """(H, W, 3) uint8 RGB -> (H, W/2) packed pairs, full-range BT.601, chroma averaged per pair."""
    r, g, b = [rgb[..., i].astype(float) for i in range(3)]
    y = 0.299 * r + 0.587 * g + 0.114 * b
    cb = 128 - 0.168736 * r - 0.331264 * g + 0.5 * b
    cr = 128 + 0.5 * r - 0.418688 * g - 0.081312 * b
    y = np.clip(np.rint(y), 0, 255).astype(np.uint32)
    cb = np.clip(np.rint((cb[:, 0::2] + cb[:, 1::2]) / 2), 0, 255).astype(np.uint32)
    cr = np.clip(np.rint((cr[:, 0::2] + cr[:, 1::2]) / 2), 0, 255).astype(np.uint32)
    return y[:, 0::2] | y[:, 1::2] << 8 | cb << 16 | cr << 24


def packed_to_rgb(words):
    y0, y1, cb, cr = [a.astype(float) for a in unpack(words)]
    h, p = words.shape
    y = np.empty((h, 2 * p))
    y[:, 0::2], y[:, 1::2] = y0, y1
    cb, cr = np.repeat(cb, 2, axis=1) - 128, np.repeat(cr, 2, axis=1) - 128
    r = y + 1.402 * cr
    g = y - 0.344136 * cb - 0.714136 * cr
    b = y + 1.772 * cb
    return np.clip(np.rint(np.stack([r, g, b], axis=-1)), 0, 255).astype(np.uint8)
