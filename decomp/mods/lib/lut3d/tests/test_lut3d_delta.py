"""lut3d_rgb_delta (lut3d_delta.S) and lut3d_rgb_with_color (lut3d.c) against an exact integer reference, run as
isolated ARMv7 routines through DriverHarness, with instruction counts per pair, and lut3d_rgb_init and
lut3d_rgb_with_color on the host. DELTA_JPEG (optional, ':'-separated) adds counts on real stills' rows."""
import ctypes
from importlib import import_module
import os
import platform
from pathlib import Path
import shlex
import struct
import tempfile
import unittest

import numpy as np

ROOT = Path(__file__).resolve().parents[5]
LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import arm_routine as ar  # noqa: E402
from tools.ctest.ninja import HostBuilder, HostLink, HostObject  # noqa: E402

RNG = np.random.default_rng(73)
NEAREST = 128                                       # lut3d.h LUT3D_ROUND_NEAREST, one lane
ROUND = (16, 144, 80, 208, 48, 176, 112, 240)       # lut3d.h lut3d_delta_round: a row's rounding level
# lut3d_delta.S ENTRIES_RGB: the R, B and G rounding terms of a lookup at the mean of 8, 4 and 1 words
RGB_ROUND = {8: (653, 724, 75), 4: (500, 547, 72), 1: (192, 192, 64)}


def cell(v, size):
    position = v * (size - 1)
    lower = min(position // 255, size - 2)
    return lower, ((position - lower * 255) * 256 + 127) // 255


def knot_cell(v, k):
    i = max(j for j in range(len(k) - 1) if v >= k[j]) if v < 255 else len(k) - 2
    return i, ((v - k[i]) * 256 + (k[i + 1] - k[i]) // 2) // (k[i + 1] - k[i])


def rgb_axes(size, knots=None):
    """lut3d_rgb_init's three axis tables (R, G, B): word strides at bit 13 over a 13-bit word offset; knots: None or
    three node-position lists."""
    out = np.zeros((3, 256), np.uint32)
    for a in range(3):
        stride = size ** a
        for v in range(256):
            lower, f = cell(v, size) if knots is None else knot_cell(v, knots[a])
            out[a, v] = f << 23 | stride << 13 | lower * stride
    return out


def quads_with_extremes(n):
    quads = RNG.integers(0, 256, (n, 4), dtype=np.uint8)
    extremes = [[y0, y1, cb, cr] for y0, y1 in ((0, 0), (0, 255), (255, 255), (128, 129))
                for cb in (0, 1, 128, 255) for cr in (0, 127, 255)]
    quads[:len(extremes)] = extremes
    return quads


def spans_at_the_thresholds(n):
    """n spans of 8 words whose sums lie around 128 and whose ends' chroma differs by about 16, and halves likewise, with
    each combination of over and under present."""
    luma, chroma = RNG.integers(0, 81, (n, 1, 1)), RNG.integers(0, 25, (n, 1, 1))
    q = np.concatenate([RNG.integers(0, 256, (n, 1, 2)) + np.rint(RNG.uniform(-1, 1, (n, 8, 2)) * luma),
                        RNG.integers(64, 192, (n, 1, 2)) + np.rint(RNG.uniform(-1, 1, (n, 8, 2)) * chroma)], -1)
    q = np.clip(q, 0, 255).astype(np.int64)
    for span in (8, 4):
        total, ends = over(q.reshape(-1, span, 4), 128)
        assert min((total & ends).sum(), (total & ~ends).sum(), (~total & ends).sum(), (~total & ~ends).sum()) > 20
    return q.reshape(-1, 4).astype(np.uint8)


def build_routine(cls, sources):
    """Link `sources` (lib/lut3d files) at arm_routine.BASE for the class's harness."""
    ar.modtest.require_toolchain()
    cls.directory = tempfile.TemporaryDirectory()
    d = Path(cls.directory.name)
    b = ar.modtest.mod.build
    q = lambda path: shlex.quote(str(path))
    cc, objcopy, nm = q(b.CC), q(b.OBJCOPY), q(b.LD[:-2] + 'nm')
    objects = [d / f'{i}.o' for i in range(len(sources))]
    b.in_toolchain([f'{cc} -std=gnu99 -O3 -marm -march=armv7-a -I {q(LIB / "include")} -c {q(LIB / s)} -o {q(o)}'
                    for s, o in zip(sources, objects)] +
                   [f'{cc} -nostdlib -Wl,-Ttext={ar.BASE:#x} -Wl,-e,0 {" ".join(q(o) for o in objects)} '
                    f'-Wl,--unresolved-symbols=ignore-all -o {q(d / "k.elf")}',
                    f'{objcopy} -O binary {q(d / "k.elf")} {q(d / "k.bin")}',
                    f'{nm} {q(d / "k.elf")} > {q(d / "k.sym")}'])
    cls.code = (d / 'k.bin').read_bytes()
    cls.symbols = {s[2]: int(s[0], 16) for s in (l.split() for l in (d / 'k.sym').read_text().splitlines())
                   if len(s) == 3}


def delta_round(rows):
    """lut3d_delta_round of row numbers, as one lane's level."""
    return np.array(ROUND)[np.asarray(rows) & 7]


def rgb_nodes(delta):
    """lut3d.h LUT3D_RGB_NODE words of (n, 3) changes of (Y, Cb, Cr), each -128..127: luma to a quarter code, chroma
    to an eighth."""
    d = np.clip(np.asarray(delta, float), -128, 127) + 128
    y, cb, cr = (np.rint(d[:, k] * s).astype(np.uint32) for k, s in ((0, 4), (1, 8), (2, 8)))
    return cb | y << 11 | cr << 21


def LUT3D_RGB(y4, cb8, cr8):
    return cb8 | y4 << 11 | cr8 << 21


def rgb_with_color(words, level, positions):
    """lut3d_rgb_with_color: rgb_nodes words of a table at node `positions` (per axis, red fastest) with each node's
    output chroma about neutral times level / 128 and its luma change kept, in the C's integers."""
    words = np.asarray(words, np.uint32)
    pos = np.asarray(positions, np.int64)
    b, g, r = (a.ravel() for a in np.meshgrid(pos, pos, pos, indexing='ij'))

    def field(f, p):
        c = p + (f.astype(np.int64) - 1024) * 1024
        return np.clip(1024 + ((c * level - p * 128 + (1 << 16)) >> 17), 0, 2040).astype(np.uint32)
    return field(words & 0x7ff, -1382 * r - 2714 * g + 4096 * b) | (words & 0x1ff800) | \
        field(words >> 21, 4096 * r - 3430 * g - 666 * b) << 21


def lookup_bytes_rgb(axes, nodes, m, round=NEAREST, words=8):
    """Blended change at mean words m (N x 4) of a table over the RGB cube (lut3d_rgb_delta): the axes are the mean word's R, G and B, with
    what the mean of `words` words dropped added back (RGB_ROUND); the nodes are rgb_nodes words, blended with
    weights in 1/32 of a cell in the kernel's lanes (luma in 1/128 with half the rounding, Cb's sum 16 bits)."""
    kr, kb, kg = RGB_ROUND[words]
    mean = (m[:, 0] + m[:, 1]) >> 1
    cb, cr = m[:, 2] - 128, m[:, 3] - 128
    r = np.clip(mean + ((359 * cr + kr) >> 8), 0, 255)
    b = np.clip(mean + ((454 * cb + kb) >> 8), 0, 255)
    g = np.clip(mean - ((183 * cr + 88 * cb + kg) >> 8), 0, 255)
    e = np.stack([axes[0][r], axes[1][g], axes[2][b]], -1).astype(np.int64)      # rgb_axes entries
    offset = e.sum(-1) & 0x1fff
    e = -np.sort(-e, axis=-1)
    stride, f = (e >> 13) & 0x3ff, e >> 26
    corners = offset[:, None] + np.c_[np.zeros(len(e), np.int64), np.cumsum(stride, -1)]
    w = np.c_[32 - f[:, 0], f[:, 0] - f[:, 1], f[:, 1] - f[:, 2], f[:, 2]]
    v = nodes[corners].astype(np.int64)
    round = np.broadcast_to(np.asarray(round, np.int64), (len(m),))
    y = ((w * (v >> 11 & 0x3ff)).sum(1) + round - (round >> 1)) >> 7 & 255
    cb = ((w * (v & 0x7ff)).sum(1) + round & 0xffff) >> 8
    cr = ((w * (v >> 21)).sum(1) + round) >> 8 & 255
    return np.stack([y, y, cb, cr], -1)


def means(q):
    if q.shape[1] == 1:
        return q[:, 0]
    if q.shape[1] == 2:
        return (q[:, 0] + q[:, 1]) >> 1
    if q.shape[1] == 4:
        return (((q[:, 0] + q[:, 1]) >> 1) + ((q[:, 2] + q[:, 3]) >> 1)) >> 1
    return (means(q[:, :4]) + means(q[:, 4:])) >> 1


def over(q, threshold):
    """Which spans of q (n, 8 or 4, 4) differ too much to share a lookup: by the sum from their mean, and by their ends'
    chroma."""
    d = np.abs(q - means(q)[:, None, :])
    return (d[:, [0, 2, 5, 7] if q.shape[1] == 8 else slice(None)].sum((1, 2)) > threshold,
            2 * np.abs(q[:, 0, 2:] - q[:, -1, 2:]).sum(1) > threshold >> 2)


def delta_reference(axes, nodes, words, span, threshold=None, threshold4=None, lookup=lookup_bytes_rgb, round=NEAREST):
    """round: the kernel's rounding level (one lane of its fourth argument), one for all or one per `span` words.
    A span shares its lookup up to a SAD of threshold over words 0, 2, 5 and 7 of 8 (all of 4), and a chroma difference
    of its first and last word of an eighth of it."""
    q = words.astype(np.int64).reshape(-1, span, 4)
    m = means(q)
    round = np.broadcast_to(np.asarray(round, np.int64), (len(q),))
    out = np.clip(q + (lookup(axes, nodes, m, round, span) - 128)[:, None, :], 0, 255)
    if threshold is not None:
        split = over(q, threshold)[0] | over(q, threshold)[1]
        one = (delta_reference(axes, nodes, words, 1, lookup=lookup, round=np.repeat(round, 4)) if span == 4 else
               delta_reference(axes, nodes, words, 4, threshold4, lookup=lookup,
                               round=np.repeat(round, 2))[0]).reshape(-1, span, 4)
        out[split] = one[split]
        return out.reshape(-1, 4).astype(np.uint8), split.mean()
    return out.reshape(-1, 4).astype(np.uint8)


def jpeg_words(path, pairs):
    """Rows of a still's center as full-range BT.601 4:2:2 words (Y0 Y1 Cb Cr)."""
    from PIL import Image
    plane_score = import_module('research.film-simulation.analysis.plane_score')
    with Image.open(path) as image:
        cx, cy = image.width // 2, image.height // 2
        crop = image.convert('RGB').crop((cx - 768, cy - 64, cx + 768, cy + 64))
        return plane_score.words(np.asarray(crop)).reshape(-1, 4)[:pairs]


class HostTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        source = HostObject(LIB / 'lut3d.c', flags=('-std=c99', '-O1', '-Wall', '-Wextra', '-Werror', '-fPIC'),
                            includes=(LIB / 'include',), optional_warnings=False)
        reuse = HostObject(LIB / 'lut3d_reuse.c', flags=('-std=c99', '-O1', '-Wall', '-Wextra', '-Werror', '-fPIC'),
                           includes=(LIB / 'include',), optional_warnings=False)
        cls.c = ctypes.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('lut3d', (source, reuse)))))

    def test_live_span_seams_preserve_source_edges(self):
        source = np.full((24, 4), 112, dtype=np.uint8)
        source[:, :2] = 100 + np.arange(24, dtype=np.uint8)[:, None]
        source[16:, :2] += 60
        words = source.copy()
        words[8:16, 2:] += np.array([32, 16], dtype=np.uint8)
        words[16:, 2:] += np.array([8, 24], dtype=np.uint8)
        edges = np.ascontiguousarray(source[[7, 8, 15, 16]])
        before = words.copy()
        self.c.FM_Lut3dSmoothSpans(ctypes.c_void_p(words.ctypes.data),
                                  ctypes.c_void_p(edges.ctypes.data), len(words))
        np.testing.assert_array_equal(words[:, :2], source[:, :2])
        np.testing.assert_array_equal(words[6:10, 2:] - 112, [(4, 2), (12, 6), (20, 10), (28, 14)])
        np.testing.assert_array_equal(words[:6], before[:6])
        np.testing.assert_array_equal(words[10:], before[10:])

    def test_reuse_row_takes_the_change_above_within_sad8(self):
        """FM_Lut3dReuseRow: spans close to the row above take its change; others run the delta walk."""
        rng = np.random.default_rng(7)
        nodes = rgb_nodes(rng.integers(-40, 41, (17 ** 3, 3)))
        lut = (ctypes.c_uint32 * (3 * 256 + 4))()
        knots = (ctypes.c_ubyte * (3 * 17))(*([round(i * 255 / 16) for i in range(17)] * 3))
        assert self.c.lut3d_rgb_init(lut, nodes.ctypes.data_as(ctypes.POINTER(ctypes.c_uint32)), 17,
                                     knots, 163, 326) == 0
        above = np.clip(np.cumsum(rng.integers(-3, 4, (64, 4)), axis=0) + 120, 0, 255).astype(np.uint8)
        below = np.clip(above.astype(int) + rng.integers(-2, 3, (64, 4)), 0, 255).astype(np.uint8)
        below[16:24] = 255 - below[16:24]            # a far span
        below[40:56] = rng.integers(0, 256, (16, 4))  # a run of two far spans
        above_out = above.copy()
        above_out[:, 2:] = np.clip(above_out[:, 2:].astype(int) + 30, 0, 255)  # change with saturation
        above_out[:, :2] = np.clip(above_out[:, :2].astype(int) - 9, 0, 255)

        def delta(words):
            out = np.ascontiguousarray(words.copy())
            pointer = out.ctypes.data_as(ctypes.c_void_p)
            self.c.lut3d_rgb_delta(lut, pointer, ctypes.c_void_p(pointer.value + out.nbytes),
                                   ctypes.c_uint32(0x00800080))
            return out

        words = below.copy()
        self.c.FM_Lut3dReuseRow(lut, ctypes.c_void_p(words.ctypes.data), ctypes.c_void_p(above.ctypes.data),
                                ctypes.c_void_p(above_out.ctypes.data), len(words), ctypes.c_uint32(0x00800080))
        expected = np.clip(below.astype(int) + above_out.astype(int) - above.astype(int), 0, 255)
        far = np.zeros(64, bool)
        far[16:24] = far[40:56] = True
        np.testing.assert_array_equal(words[~far], expected[~far])
        np.testing.assert_array_equal(words[16:24], delta(below[16:24]))
        np.testing.assert_array_equal(words[40:56], delta(below[40:56]))

    def test_rgb_axes(self):
        firmware = [list(range(0, 256, 16)) + [255]] * 3
        for size, knots in ((9, None), (17, None), (17, firmware)):
            lut = (ctypes.c_uint32 * (3 * 256 + 4))()
            nodes = (ctypes.c_uint32 * size ** 3)()
            k = bytes(sum(knots, [])) if knots else None
            self.assertEqual(self.c.lut3d_rgb_init(lut, nodes, size, k, 48, 96), 0)
            np.testing.assert_array_equal(np.frombuffer(lut, np.uint32)[:768].reshape(3, 256), rgb_axes(size, knots))
        self.assertNotEqual(self.c.lut3d_rgb_init(lut, nodes, 18, None, 48, 96), 0)
        bad = list(range(0, 256, 16)) + [254]
        self.assertNotEqual(self.c.lut3d_rgb_init(lut, nodes, 17, bytes(firmware[0] * 2 + bad), 48, 96), 0)

    @unittest.skipIf(platform.machine().startswith('armv'), 'the C kernel is for widths without the ARMv7 one')
    def test_c_kernel_matches_reference(self):
        """lut3d_rgb_delta in C, as the aarch64 bodies run it."""
        k17 = (*range(0, 256, 16), 255)
        axes, nodes = rgb_axes(17, [list(k17)] * 3), RNG.integers(0, 1 << 32, 17 ** 3, dtype=np.uint32)
        smooth = np.clip(np.cumsum(RNG.integers(-3, 4, (1024, 4)), 0) + 128, 0, 255).astype(np.uint8)
        words = np.concatenate([spans_at_the_thresholds(2048), smooth, quads_with_extremes(1024)])

        class Lut(ctypes.Structure):
            _fields_ = [('axis', ctypes.c_uint32 * 768), ('nodes', ctypes.c_void_p), ('sad4', ctypes.c_uint32),
                        ('sad8', ctypes.c_uint32)]
        lut = Lut((ctypes.c_uint32 * 768)(*axes.ravel().tolist()), nodes.ctypes.data, 128, 128)
        for level in (NEAREST, *ROUND[:2]):
            out = np.frombuffer(words.tobytes(), np.uint8).copy()
            self.c.lut3d_rgb_delta(ctypes.byref(lut), ctypes.c_void_p(out.ctypes.data),
                                   ctypes.c_void_p(out.ctypes.data + out.nbytes), level * 0x00010001)
            np.testing.assert_array_equal(out.reshape(-1, 4),
                                          delta_reference(axes, nodes, words, 8, 128, 128, round=level)[0])

    def test_rgb_with_color(self):
        """The C's words are the reference's at every COLOR level, in place too, on words at the field limits;
        level 128 keeps the table, and a neutral node's change scales with the level."""
        k17 = (*range(0, 256, 16), 255)
        for size, knots in ((17, k17), (9, None)):
            n = size ** 3
            words = rgb_nodes(RNG.uniform(-128, 127.9, (n, 3)))
            words[:8] = [LUT3D_RGB(*f) for f in ((0, 0, 0), (1020, 2040, 2040), (0, 2040, 0), (512, 0, 2040),
                                                 (512, 1024, 1024), (4, 7, 2033), (1019, 1, 1), (3, 1023, 1025))]
            k = bytes(list(knots) * 3) if knots else None
            positions = knots or [(i * 255 + (size - 1) // 2) // (size - 1) for i in range(size)]
            for level in (102, 109, 115, 122, 128, 134, 141, 147, 154, 0, 255):
                out = (ctypes.c_uint32 * n)()
                self.c.lut3d_rgb_with_color(out, words.ctypes.data_as(ctypes.POINTER(ctypes.c_uint32)), size, k, level)
                np.testing.assert_array_equal(np.frombuffer(out, np.uint32), rgb_with_color(words, level, positions))
                inplace = (ctypes.c_uint32 * n)(*words)
                self.c.lut3d_rgb_with_color(inplace, inplace, size, k, level)
                np.testing.assert_array_equal(np.frombuffer(inplace, np.uint32), np.frombuffer(out, np.uint32))
            np.testing.assert_array_equal(rgb_with_color(words, 128, positions), words)
        self.assertEqual(rgb_with_color(np.array([LUT3D_RGB(512, 1104, 944)], np.uint32), 154, [0])[0] & 0x7ff,
                         1024 + round(80 * 154 / 128))


class RgbWithColorKernelTests(unittest.TestCase):
    """lut3d_rgb_with_color built for the camera: the reference's words, and its cost at join for a 17^3 table."""
    setUp, tearDown, call = ar.ArmRoutine.setUp, ar.ArmRoutine.tearDown, ar.ArmRoutine.call

    @classmethod
    def setUpClass(cls):
        build_routine(cls, ('lut3d.c',))

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def test_17_cube_at_color_plus_4(self):
        k17 = (*range(0, 256, 16), 255)
        words = rgb_nodes(RNG.uniform(-128, 127.9, (17 ** 3, 3)))
        nodes, knots = self.h.alloc(words.nbytes), self.h.alloc(51)
        self.h.write(nodes, words.astype('<u4').tobytes())
        self.h.write(knots, bytes(k17 * 3))
        count = self.call('lut3d_rgb_with_color', (nodes, nodes, 17, knots, 154), 400 * 17 ** 3)
        np.testing.assert_array_equal(np.frombuffer(self.h.read(nodes, words.nbytes), '<u4'),
                                      rgb_with_color(words, 154, k17))
        print(f'lut3d_rgb_with_color: {count} instructions for 17^3 nodes ({count / 17 ** 3:.1f} per node)')


class StillDitherKernelTests(unittest.TestCase):
    setUp, tearDown, call, plane, read_plane = (ar.ArmRoutine.setUp, ar.ArmRoutine.tearDown, ar.ArmRoutine.call,
                                                ar.ArmRoutine.plane, ar.ArmRoutine.read_plane)

    @classmethod
    def setUpClass(cls):
        build_routine(cls, ('lut3d_delta.S', 'lut3d.c'))
        HostTests.setUpClass()
        cls.portable = HostTests.c

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def test_fractional_still_dither_and_sharp_edges(self):
        knots = [list(range(0, 256, 16)) + [255]] * 3
        axes = rgb_axes(17, knots)
        nodes = np.full(17 ** 3, LUT3D_RGB(513, 1021, 1029), dtype='<u4')
        arm_nodes = self.h.alloc(nodes.nbytes)
        self.h.write(arm_nodes, nodes.tobytes())
        arm_lut = self.h.alloc(3084)
        self.h.write(arm_lut, axes.astype('<u4').tobytes() + struct.pack('<III', arm_nodes, 96, 192))
        host_lut = (ctypes.c_uint32 * (3 * 256 + 4))()
        self.assertEqual(self.portable.lut3d_rgb_init(
            host_lut, ctypes.c_void_p(nodes.ctypes.data), 17, bytes(sum(knots, [])), 96, 192), 0)
        # Two complete dither periods and an uneven texture-and-tail section.
        original = np.tile(np.array([101, 101, 142, 111], dtype=np.uint8), (75, 1))
        original[64:72:2, :] = [255, 0, 255, 0]
        original[72:, :] = [255, 255, 128, 128]
        start = self.plane(original)
        planes = []
        for row in range(32):
            self.h.write(start, original.tobytes())
            self.call('lut3d_rgb_still_dither', (arm_lut, start, start + original.nbytes, 7, row, 1), 30000)
            actual = self.read_plane(start, original)
            expected = original.copy()
            self.portable.lut3d_rgb_still_dither(
                host_lut, ctypes.c_void_p(expected.ctypes.data),
                ctypes.c_void_p(expected.ctypes.data + expected.nbytes), 7, row, 1)
            np.testing.assert_array_equal(actual, expected)
            np.testing.assert_array_equal(actual[64:72], delta_reference(axes, nodes, original[64:72], 1))
            np.testing.assert_array_equal(actual[72:, :2], original[72:, :2])
            planes.append(actual[:64])
        np.testing.assert_array_equal(np.mean(planes, axis=(0, 1)), [101.25, 101.25, 141.625, 111.625])


class DeltaKernelTests(unittest.TestCase):
    setUp, tearDown, call, plane, read_plane = (ar.ArmRoutine.setUp, ar.ArmRoutine.tearDown, ar.ArmRoutine.call,
                                                ar.ArmRoutine.plane, ar.ArmRoutine.read_plane)

    @classmethod
    def setUpClass(cls):
        build_routine(cls, ('lut3d_delta.S',))

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def run_kernel(self, name, nodes, axes, words, threshold=0, round=NEAREST):
        n = self.h.alloc(nodes.nbytes)
        self.h.write(n, nodes.astype('<u4').tobytes())
        lut = self.h.alloc(3084)
        t4, t8 = threshold if isinstance(threshold, tuple) else (threshold, 0)
        self.h.write(lut, axes.astype('<u4').tobytes() + struct.pack('<III', n, t4, t8))
        p = self.plane(words)
        count = self.call(name, (lut, p, p + words.nbytes, round * 0x00010001), 300 + 120 * len(words))
        return self.read_plane(p, words), count

    def test_rgb_delta_matches_reference(self):
        words = quads_with_extremes(4096)
        firmware = [list(range(0, 256, 16)) + [255]] * 3     # a 17^3 table's own nodes: 0, 16 ... 240, 255
        for size, knots in ((9, None), (2, None), (7, None), (17, None), (17, firmware)):
            axes = rgb_axes(size, knots)
            nodes = RNG.integers(0, 1 << 32, size ** 3, dtype=np.uint32)
            for t4, t8, level in ((0, 0, NEAREST), (1 << 20, 1 << 20, 0), (1 << 20, 0, 255), (48, 96, NEAREST),
                                  (48, 96, ROUND[0]), (48, 96, ROUND[7])):
                expected, split_share = delta_reference(axes, nodes, words, 8, t8, t4, round=level)
                out, count = self.run_kernel('lut3d_rgb_delta', nodes, axes, words, (t4, t8), level)
                np.testing.assert_array_equal(out, expected)
                if size == 9:
                    print(f'lut3d_rgb_delta T4={t4} T8={t8}: {count / len(words):.2f} per pair')
                    # Keep the R4-scheduled walk budgets. The chroma edge check
                    # adds four instructions to each four-word half of a split span.
                    bound = {(1 << 20, 1 << 20): 16.1, (1 << 20, 0): 31.3}.get((t4, t8), 101.8)
                    self.assertLess(count / len(words), bound + split_share,
                                    ('EXR II ARM32 kernel (X70, X-E2, X-E2S)', t4, t8, level))

    def test_exact_rgb_delta_matches_reference_on_runs_and_tails(self):
        rng = np.random.default_rng(128)
        knots = [list(range(0, 256, 16)) + [255]] * 3
        axes = rgb_axes(17, knots)
        nodes = rgb_nodes(rng.uniform(-128, 127.9, (17 ** 3, 3)))
        colors = rng.integers(0, 256, (8, 4), dtype=np.uint8)
        words = np.repeat(colors, (1, 2, 1, 4, 3, 1, 2, 1), axis=0)
        for size in (1, 3, 7, 8, 9, 15):
            for level in (0, NEAREST, 255):
                row = words[:size]
                expected = delta_reference(axes, nodes, row, 1, round=level)
                out, _ = self.run_kernel('lut3d_rgb_exact', nodes, axes, row, round=level)
                np.testing.assert_array_equal(out, expected)

    def test_rgb_delta_on_the_shipped_tables_whole_and_split(self):
        """The X-E2S's own 17^3 tables (every level, and COLOR -4 and +4 of each), random and saturated nodes, on a
        plane that takes every path: each row as the camera walks it (its lut3d_delta_round), and the same row in
        two calls split at a 32-byte group, as lib/plane-bands may cut a band, give the reference's bytes."""
        import importlib.util
        spec = importlib.util.spec_from_file_location('film_tables_still', LIB.parent / 'film-tables/still/generate.py')
        generate = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(generate)
        k17 = (*range(0, 256, 16), 255)
        tables = [rgb_with_color(w, level, k17) for words, _, levels, rgb, _ in
                  generate.tables(set(), 'xe2s-111').values() if rgb == 17 and words.size
                  for w in words.reshape(max(1, len(levels)), -1) for level in (128, 102, 154)]
        tables += [RNG.integers(0, 1 << 32, 17 ** 3, dtype=np.uint32), np.full(17 ** 3, 0xffffffff, np.uint32)]
        self.assertGreater(len(tables), 8)
        axes = rgb_axes(17, [list(k17)] * 3)
        smooth = np.clip(np.cumsum(RNG.integers(-3, 4, (1024, 4)), 0) + 128, 0, 255).astype(np.uint8)
        words = np.concatenate([smooth, quads_with_extremes(1024)])
        for nodes in tables:
            for row in (0, 5):
                level = int(ROUND[row & 7])
                expected = delta_reference(axes, nodes, words, 8, 128, 128, round=level)[0]
                whole, _ = self.run_kernel('lut3d_rgb_delta', nodes, axes, words, (128, 128), level)
                np.testing.assert_array_equal(whole, expected)
                cut = 8 * 97
                halves = [self.run_kernel('lut3d_rgb_delta', nodes, axes, part, (128, 128), level)[0]
                          for part in (words[:cut], words[cut:])]
                np.testing.assert_array_equal(np.concatenate(halves), expected)

    def test_a_few_words_of_another_hue_split_the_span(self):
        """1 to 4 of a span's 8 words in a second hue at the same luma, anywhere in it: every word takes its own color's
        change, as a flat span of it does, though the span's sum is under sad8. Where both ends are of one hue, a word or
        two between them may keep the shared change; ends that differ by an eighth of the threshold or less share."""
        i = np.arange(17 ** 3)
        nodes = rgb_nodes(np.c_[-4 * (i % 17), i * 0, i * 0])                 # dY falls with red
        axes, gray, teal = rgb_axes(17), [160, 160, 128, 128], [160, 160, 136, 104]

        def run(words):
            return self.run_kernel('lut3d_rgb_delta', nodes, axes, words, (128, 128))[0][:, 0].astype(int)
        flat = {c: run(np.tile(np.array([v], np.uint8), (8, 1)))[0] for c, v in (('gray', gray), ('teal', teal))}
        self.assertGreater(flat['teal'] - flat['gray'], 6)
        for count in range(1, 8):                             # an edge across the span: one end is teal
            for teal_first in (True, False):
                words = np.tile(np.array([gray], np.uint8), (8, 1))
                words[:count if teal_first else None][-count if not teal_first else None:] = teal
                self.assertFalse(over(words.astype(np.int64)[None], 128)[0][0])
                own = [flat['teal' if tuple(w) == tuple(teal) else 'gray'] for w in words.tolist()]
                self.assertLessEqual(np.abs(run(words) - own).max(), 1)       # a word's lookup rounds its own way
        near = np.tile(np.array([gray], np.uint8), (8, 1))
        near[7, 2:] = [136, 120]
        self.assertEqual(len(set(run(near))), 1)

    def test_rgb_delta_at_the_thresholds(self):
        """Spans whose luma and chroma differences lie around both limits: every path taken, the reference's bytes."""
        words, axes = spans_at_the_thresholds(2048), rgb_axes(17)
        nodes = RNG.integers(0, 1 << 32, 17 ** 3, dtype=np.uint32)
        for level in ROUND[:2]:
            out, _ = self.run_kernel('lut3d_rgb_delta', nodes, axes, words, (128, 128), level)
            np.testing.assert_array_equal(out, delta_reference(axes, nodes, words, 8, 128, 128, round=level)[0])

    def test_rgb_lookup_reads_the_node_of_its_color(self):
        """A gray span reads its own green node (the mean's G term is under a code; R and B read 2 codes up): every
        node holds dY = its green index, so a flat gray plane rises by its level's node."""
        i = np.arange(729)
        nodes = rgb_nodes(np.c_[i // 9 % 9, i * 0, i * 0])
        for gray, node in ((0, 0), (128, 4), (255, 8)):
            words = np.tile(np.array([[gray, gray, 128, 128]], np.uint8), (64, 1))
            out, _ = self.run_kernel('lut3d_rgb_delta', nodes, rgb_axes(9), words, (48, 96))
            self.assertTrue((out[:, :2].astype(int) == min(gray + node, 255)).all() and (out[:, 2:] == 128).all())

    def test_rows_keep_a_fraction(self):
        """Nodes of +1 and 0 blend to a change of 0.5 code at mid-cell: over lut3d_delta_round's eight rows half the
        rows take it, where LUT3D_ROUND_NEAREST gives every row the whole code."""
        axes = rgb_axes(2)
        nodes = rgb_nodes([[k >> 1 & 1, 0, 0] for k in range(8)])      # dY = the green index
        words = np.tile(np.array([[128, 128, 128, 128]], np.uint8), (8, 1))
        rise = [int(self.run_kernel('lut3d_rgb_delta', nodes, axes, words, (48, 96), level)[0][0, 0]) - 128
                for level in ROUND]
        self.assertEqual(sum(rise), 4)
        self.assertEqual(int(self.run_kernel('lut3d_rgb_delta', nodes, axes, words, (48, 96))[0][0, 0]) - 128, 1)

    def test_rgb_nodes_keep_their_fraction(self):
        """Every node holds +0.25 luma, -0.375 Cb and +0.125 Cr: over the eight rows that is 2, -3 and 1 codes."""
        nodes = rgb_nodes(np.tile([0.25, -0.375, 0.125], (8, 1)))
        words = np.tile(np.array([[100, 100, 120, 140]], np.uint8), (8, 1))
        total = sum(self.run_kernel('lut3d_rgb_delta', nodes, rgb_axes(2), words, (48, 96), level)[0][0].astype(int)
                    - words[0] for level in ROUND)
        self.assertEqual(list(total), [2, 2, -3, 1])

    def test_no_change_is_identity(self):
        words = quads_with_extremes(1024)
        out, _ = self.run_kernel('lut3d_rgb_delta', np.full(9 ** 3, LUT3D_RGB(512, 1024, 1024), np.uint32), rgb_axes(9),
                                 words, (48, 96))
        np.testing.assert_array_equal(out, words)

    @unittest.skipUnless(os.environ.get('DELTA_JPEG'), 'DELTA_JPEG names stills')
    def test_on_stills(self):
        nodes = RNG.integers(0, 1 << 32, 9 ** 3, dtype=np.uint32)
        for path in os.environ['DELTA_JPEG'].split(':'):
            words = jpeg_words(path, 32768)
            even = rgb_axes(9)
            expected, share = delta_reference(even, nodes, words, 8, 96, 48)
            out, count = self.run_kernel('lut3d_rgb_delta', nodes, even, words, (48, 96))
            np.testing.assert_array_equal(out, expected)
            print(f'{Path(path).name} lut3d_rgb_delta: span-8 fallback {share:.3f}, {count / len(words):.2f} per pair')


if __name__ == '__main__':
    unittest.main()
