"""lib/mist compiled for the host against the prototype (reference_mist.py with params.json, the final model).

The C pipeline works on the camera's packed Y0 Y1 Cb Cr raster with 16-pixel cells; the prototype on float
linear RGB at full resolution with 1/8, 1/16 and 1/32 planes. Both render the same pictures for every type
and grade; the reference output goes through the same 4:2:2 round trip, then the 8-bit luma must agree
within MEAN_LIMIT levels on average and MAX_LIMIT at the 99.9th percentile. The pictures: the prototype's
synthetic scene (tests/fixtures/synthetic.png) and, when present, its real inputs (the folder MIST_PROTO_INPUTS names;
not in the repository). No emulator or camera: C arithmetic only.
"""
import ctypes as ct
import importlib
import json
import os
from pathlib import Path
import sys
import unittest

import numpy as np
from PIL import Image
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
ROOT = HERE.parents[4]
U32, U16, U8 = ct.c_uint, ct.c_ushort, ct.c_ubyte
TYPES, GRADES = ('BLACK', 'WHITE', 'WARM'), ('1/8', '1/4', '1/2', '1')
# Mean luma within 0.8 levels on photographs and 2 on the synthetic scene; the 99.9th percentile within 8
# levels on photographs and 20 on the synthetic scene, whose isolated pinpoint lamps on black differ most:
# the prototype's near field runs on a 1/8 plane, the camera's on the 1/16 cells (memory), so the glow's
# first 10-60 px around a tiny core is a little broader and brighter.
MEAN_LIMIT, SYNTHETIC_MEAN_LIMIT, MAX_LIMIT, SYNTHETIC_MAX_LIMIT = 0.8, 2.0, 8.0, 20.0
# Other cell sizes (the X100F's 24-pixel cells) and picture sizes, (photograph, synthetic): the gate's decisions
# match; what grows is the near field's error beside the synthetic scene's pinpoint lamps, the near field
# running on the cells (one 24- or 32-pixel cell is wider than the prototype's 8-pixel near plane).
CELL_SIZES = (16, 24, 32)
CELL_MEAN_LIMIT = {16: (MEAN_LIMIT, SYNTHETIC_MEAN_LIMIT), 24: (1.0, 2.5), 32: (1.0, 2.5)}
CELL_MAX_LIMIT = {16: (MAX_LIMIT, SYNTHETIC_MAX_LIMIT), 24: (MAX_LIMIT, 36.0), 32: (MAX_LIMIT, 36.0)}
PROTO_INPUTS = Path(os.environ.get('MIST_PROTO_INPUTS', '/nonexistent/mist-proto/inputs'))


class Config(ct.Structure):
    _fields_ = [('reduction', U32), ('scale', U32), ('sigma', U32 * 3), ('weight', U32 * 3), ('eta', U32),
                ('passes', U32), ('saturation', U32), ('gain', U32 * 3), ('knee', U32), ('core_gain', U32),
                ('shoulder_gain', U32), ('core_radius', U32), ('clip_window', U32), ('ring_radius', U32),
                ('ring_power', U32), ('veil', U32), ('lift', U32), ('highlights', U32)]


class Tables(ct.Structure):
    _fields_ = [('ready', U32), ('draft', U32), ('linear', U16 * 256), ('midpoint', U16 * 256), ('inverse', U8 * 4096), ('shadow', U16 * 256),
                ('retain', U16 * 256), ('chroma', U16 * 256), ('shoulder', (U16 * 17) * 256), ('direct', U8 * 256),
                ('overall', ct.c_short * 2), ('dither', U16 * 256), ('veil_built', U32),
                ('look', ((U8 * 256) * 256) * 3), ('scratch_frac', U32 * 256), ('scratch_logs', ct.c_int * 256),
                ('config', Config)]


class Raster(ct.Structure):
    _fields_ = [('data', ct.POINTER(U8)), ('width', U32), ('height', U32), ('stride', U32), ('gray', U32)]


class Shot(ct.Structure):
    _fields_ = [('image', ct.c_ulonglong * 3), ('samples', U32), ('active', U32), ('flags', U32), ('step', U32),
                ('cursor', U32), ('veil', U32), ('lit', ct.c_int), ('hmax', U32)]


PLANES = 9


class Workspace(ct.Structure):
    _fields_ = [('plane', ct.POINTER(U16) * PLANES), ('cells', U32), ('accumulators', ct.POINTER(U32)),
                ('accumulator_capacity', U32), ('shot', ct.POINTER(Shot))]


def accumulators(columns):
    return columns * (14 + 6 * 9 + 5 * 5) + 2048          # X70_MIST_ACCUMULATORS


def build():
    flags = ('-O2', '-fno-strict-aliasing', '-Wall', '-Wextra', '-Werror')
    includes = ((LIB/'include').relative_to(ROOT), (LIB.parent/'color/include').relative_to(ROOT))
    objects = tuple(HostObject((LIB/name).relative_to(ROOT), flags, includes, optional_warnings=False)
                    for name in ('mist.c', 'setting.c'))
    library = HostBuilder(ROOT).build_library(HostLink('mist-host', objects))
    dll = ct.CDLL(str(library))
    dll.x70_mist_prepare.argtypes = [ct.POINTER(Config), ct.POINTER(Tables)]
    dll.x70_mist_setting_config.argtypes = [U32, U32, ct.POINTER(Config)]
    dll.x70_mist_setting_shape.argtypes = [U32, U32, ct.POINTER(Config)]
    dll.x70_mist_process.argtypes = [ct.POINTER(Raster), ct.POINTER(Tables), ct.POINTER(Workspace)]
    dll.x70_mist_begin.argtypes = [ct.POINTER(Raster), ct.POINTER(Tables), ct.POINTER(Workspace)]
    dll.x70_mist_step.argtypes = [ct.POINTER(Raster), ct.POINTER(Tables), ct.POINTER(Workspace), U32]
    return dll


def to_packed(rgb):
    r, g, b = (rgb[..., i].astype(float) for i in range(3))
    y = 0.299 * r + 0.587 * g + 0.114 * b
    cb = 128 - 0.168736 * r - 0.331264 * g + 0.5 * b
    cr = 128 + 0.5 * r - 0.418688 * g - 0.081312 * b
    h, w = y.shape
    p = np.zeros((h, w // 2, 4), np.uint8)
    p[..., 0] = np.clip(np.rint(y[:, 0::2]), 0, 255); p[..., 1] = np.clip(np.rint(y[:, 1::2]), 0, 255)
    p[..., 2] = np.clip(np.rint((cb[:, 0::2] + cb[:, 1::2]) / 2), 0, 255)
    p[..., 3] = np.clip(np.rint((cr[:, 0::2] + cr[:, 1::2]) / 2), 0, 255)
    return p


def to_rgb(p):
    y = p[..., :2].reshape(p.shape[0], -1).astype(float)
    cb = np.repeat(p[..., 2], 2, 1).astype(float) - 128
    cr = np.repeat(p[..., 3], 2, 1).astype(float) - 128
    rgb = np.stack([y + 1.402 * cr, y - 0.344136 * cb - 0.714136 * cr, y + 1.772 * cb], -1)
    return np.uint8(np.clip(np.rint(rgb), 0, 255))


def luma(rgb):
    return rgb.astype(float) @ np.array([0.299, 0.587, 0.114])


def reference():
    sys.modules['mist_v1'] = importlib.import_module('decomp.mods.lib.mist.tests.reference_mist_v1')
    return importlib.import_module('decomp.mods.lib.mist.tests.reference_mist')


def pictures():
    out = [('synthetic', HERE/'fixtures/synthetic.png')]
    if PROTO_INPUTS.is_dir():
        out += [(p.stem, p) for p in sorted(PROTO_INPUTS.glob('real-*.jpg'))]
    return out


def load(path):
    with Image.open(path) as im:
        rgb = np.asarray(im.convert('RGB'))
    return rgb[:, :rgb.shape[1] // 2 * 2]


class MistEngine:
    def __init__(self):
        self.dll = build()

    def config(self, kind, grade):
        c = Config()
        assert self.dll.x70_mist_setting_config(kind, grade, ct.byref(c)) == 0
        return c

    def run(self, config, packed, padding=8, units=None, draft=None, gray=0):
        """The engine on a packed raster: x70_mist_process, or with `units` x70_mist_begin and x70_mist_step
        slices of that many units (returns the raster and the number of slices). `gray`: a monochrome film's."""
        tables = Tables()
        assert self.dll.x70_mist_prepare(ct.byref(config), ct.byref(tables)) == 0
        if draft is not None and not draft:
            tables.draft = 4                # force the full-size path at this raster (reference)
        h, pairs, _ = packed.shape
        stride = pairs * 4 + padding
        raster = np.full(h * stride + 64, 0xa7, np.uint8)
        rows = raster[:h * stride].reshape(h, stride)
        rows[:, :pairs * 4] = packed.reshape(h, pairs * 4)
        r = config.reduction
        mw, mh = (pairs * 2 + r - 1) // r, (h + r - 1) // r
        cells = max(mw * mh, 3 * ((mw + 1) // 2) * ((mh + 1) // 2))
        self.keep = planes = [(U16 * cells)() for _ in range(PLANES)]
        capacity = accumulators(mw)
        sums, shot = (U32 * capacity)(), Shot()
        cast = lambda p: ct.cast(p, ct.POINTER(U16))
        workspace = Workspace((ct.POINTER(U16) * PLANES)(*[cast(p) for p in planes]), cells,
                              ct.cast(sums, ct.POINTER(U32)), capacity, ct.pointer(shot))
        descriptor = Raster(raster.ctypes.data_as(ct.POINTER(U8)), pairs * 2, h, stride, gray)
        args = (ct.byref(descriptor), ct.byref(tables), ct.byref(workspace))
        slices = 0
        if units is None:
            status = self.dll.x70_mist_process(*args)
        else:
            status = self.dll.x70_mist_begin(*args)
            while status == 0 or status == 1:
                status = self.dll.x70_mist_step(*args, units)
                slices += 1
                if status == 0:
                    break
        assert status == 0, status
        assert (rows[:, pairs * 4:] == 0xa7).all() and (raster[h * stride:] == 0xa7).all(), 'nothing outside the raster'
        out = rows[:, :pairs * 4].reshape(h, pairs, 4).copy()
        return out if units is None else (out, slices)


class MistHost(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.engine = MistEngine()
        cls.ref = reference()
        cls.params = json.loads((LIB/'params.json').read_text())

    def render_reference(self, rgb, kind, grade):
        img = self.ref.linear(rgb.astype(np.float32) / 255)
        out = self.ref.render(img, self.ref.row_for(self.params, kind, grade), self.params)
        return np.uint8(np.clip(self.ref.srgb(out), 0, 1) * 255 + 0.5)

    def compare(self, name, rgb, kind, t, g):
        ours = to_rgb(self.engine.run(self.engine.config(t, g + 1), to_packed(rgb)))
        theirs = to_rgb(to_packed(self.render_reference(rgb, kind, GRADES[g])))
        d = np.abs(luma(ours) - luma(theirs))
        return dict(picture=name, type=kind, grade=GRADES[g], mean=float(d.mean()),
                    p999=float(np.percentile(d, 99.9)), max=float(d.max()),
                    effect=float(np.abs(luma(theirs) - luma(to_rgb(to_packed(rgb)))).mean()))

    def test_every_type_and_grade_matches_the_prototype(self):
        for name, path in pictures():
            rgb = load(path)
            for t, kind in enumerate(TYPES):
                for g in range(4):
                    with self.subTest(picture=name, type=kind, grade=GRADES[g]):
                        r = self.compare(name, rgb, kind, t, g)
                        print(json.dumps(r), flush=True)
                        synthetic = name == 'synthetic'
                        self.assertLessEqual(r['mean'], SYNTHETIC_MEAN_LIMIT if synthetic else MEAN_LIMIT, r)
                        self.assertLessEqual(r['p999'], SYNTHETIC_MAX_LIMIT if synthetic else MAX_LIMIT, r)

    def test_slicing_does_not_change_the_output(self):
        """x70_mist_step in slices of 1 and 7 units, and all at once, give byte-identical rasters (and the
        same as x70_mist_process), on the synthetic scene for each type."""
        packed = to_packed(load(HERE/'fixtures/synthetic.png'))
        for t in range(3):
            whole = self.engine.run(self.engine.config(t, 4), packed)
            for units in (1, 7, 1 << 30):
                with self.subTest(type=TYPES[t], units=units):
                    out, slices = self.engine.run(self.engine.config(t, 4), packed, units=units)
                    self.assertTrue(np.array_equal(out, whole))
                    if units == 1:
                        self.assertGreater(slices, 300, 'every unit a slice')

    def test_cell_sizes_and_picture_sizes_match_the_prototype(self):
        """The gate's window, component area and radii follow the picture's width, not the cell size: 16-,
        24- and 32-pixel cells on the synthetic scene and a photograph, each at its size and at 3/4 of it,
        stay within the limits against the prototype (BLACK 1, the strongest). (Larger copies of the synthetic
        scene are no test: there each window half's area sits within 1-3% of the prototype's limit, so its own
        16-pixel grid decides.)"""
        def smaller(rgb):
            size = (rgb.shape[1] * 3 // 8 * 2, rgb.shape[0] * 3 // 4)
            return np.asarray(Image.fromarray(rgb).resize(size, Image.BOX))
        rgb = load(HERE/'fixtures/synthetic.png')
        pictures = [('synthetic', rgb), ('synthetic x3/4', smaller(rgb))]
        if (PROTO_INPUTS/'real-1.jpg').is_file():
            real = load(PROTO_INPUTS/'real-1.jpg')
            pictures += [('real-1', real), ('real-1 x3/4', smaller(real))]
        for name, picture in pictures:
            theirs = to_rgb(to_packed(self.render_reference(picture, 'BLACK', '1')))
            for cell in CELL_SIZES:
                with self.subTest(picture=name, cell=cell):
                    config = self.engine.config(0, 4)
                    config.reduction = cell
                    d = np.abs(luma(to_rgb(self.engine.run(config, to_packed(picture)))) - luma(theirs))
                    r = dict(picture=name, cell=cell, mean=float(d.mean()), p999=float(np.percentile(d, 99.9)))
                    print(json.dumps(r), flush=True)
                    synthetic = name.startswith('synthetic')
                    self.assertLessEqual(r['mean'], CELL_MEAN_LIMIT[cell][synthetic], r)
                    self.assertLessEqual(r['p999'], CELL_MAX_LIMIT[cell][synthetic], r)

    def test_draft_prepare_is_within_tolerance(self):
        """The draft's deferred tables, near-field 2-pass blur and reciprocal table stay within 3 levels of
        any packed channel (Y0, Y1, Cb, Cr) and 0.5 on average of the full path at the draft's 768 x 512,
        cell 4, scale 205 geometry (every type, full and 1/8 grades); the full path is the reference."""
        with Image.open(HERE/'fixtures/synthetic.png') as im:
            rgb = np.asarray(im.convert('RGB').resize((768, 512), Image.Resampling.BICUBIC))
        packed = to_packed(rgb[:, :768])
        for t in range(3):
            for g in (1, 4):
                config = self.engine.config(t, g)
                config.reduction, config.scale = 4, 205
                full = self.engine.run(config, packed, draft=False)
                draft = self.engine.run(config, packed)
                d = np.abs(full.astype(int) - draft.astype(int))
                with self.subTest(type=TYPES[t], grade=GRADES[g - 1]):
                    self.assertLessEqual(int(d.max()), 3)
                    self.assertLessEqual(float(d.mean()), 0.5)

    def test_off_and_refusals(self):
        c = Config()
        self.assertEqual(self.engine.dll.x70_mist_setting_config(0, 0, ct.byref(c)), -22, 'OFF has no configuration')
        self.assertEqual(self.engine.dll.x70_mist_setting_config(3, 1, ct.byref(c)), -22)
        self.assertEqual(self.engine.dll.x70_mist_setting_config(0, 5, ct.byref(c)), -22)
        tables = Tables()
        for field, value in (('reduction', 3), ('reduction', 66), ('eta', 4097), ('passes', 0), ('passes', 5),
                             ('saturation', 8193), ('knee', 65536), ('ring_radius', 5), ('core_gain', 256)):
            with self.subTest(field=field, value=value):
                bad = self.engine.config(0, 2)
                setattr(bad, field, value)
                self.assertEqual(self.engine.dll.x70_mist_prepare(ct.byref(bad), ct.byref(tables)), -22)

    def test_grades_get_stronger_and_warm_is_warm(self):
        rgb = load(HERE/'fixtures/synthetic.png')
        base = to_rgb(to_packed(rgb)).astype(float)
        for t, kind in enumerate(TYPES):
            change = [np.abs(to_rgb(self.engine.run(self.engine.config(t, g + 1), to_packed(rgb))).astype(float)
                             - base).mean() for g in range(4)]
            self.assertEqual(change, sorted(change), (kind, change))
        warm = to_rgb(self.engine.run(self.engine.config(2, 3), to_packed(rgb))).astype(float) - base
        black = to_rgb(self.engine.run(self.engine.config(0, 3), to_packed(rgb))).astype(float) - base
        self.assertGreater((warm[..., 0] - warm[..., 2]).mean(), (black[..., 0] - black[..., 2]).mean() + 1)


    def test_a_gray_raster_is_not_tinted(self):
        """A monochrome film's gray picture (x70_mist_raster.gray): WARM leaves Cb and Cr at 128."""
        rgb = load(HERE/'fixtures/synthetic.png')
        gray = to_packed(np.repeat(luma(rgb)[..., None].astype(np.uint8), 3, axis=2))
        gray[..., 2:] = 128
        for g in range(4):
            tinted = self.engine.run(self.engine.config(2, g + 1), gray)
            plain = self.engine.run(self.engine.config(2, g + 1), gray, gray=1)
            self.assertTrue((tinted[..., 2:] != 128).any(), GRADES[g])
            self.assertTrue((plain[..., 2:] == 128).all(), GRADES[g])
            self.assertTrue((plain[..., :2] != gray[..., :2]).any(), GRADES[g])

    def shaped(self, highlights, spread, kind=0, grade=4):
        c = self.engine.config(kind, grade)
        self.assertEqual(self.engine.dll.x70_mist_setting_shape(highlights, spread, ct.byref(c)), 0)
        return c

    def test_highlights_only_spreads_only_the_bright_cores(self):
        rgb = load(HERE/'fixtures/synthetic.png')
        c = self.engine.config(0, 4)
        self.assertEqual(self.engine.dll.x70_mist_setting_shape(2, 0, ct.byref(c)), -22)
        self.assertEqual(self.engine.dll.x70_mist_setting_shape(0, 3, ct.byref(c)), -22)
        # A dim scene (no bright core): the whole-picture mist softens it, HIGHLIGHTS ONLY leaves it as it is.
        dim = to_packed((rgb.astype(np.uint16) * 2 // 5).astype(np.uint8))
        self.assertTrue((self.engine.run(self.engine.config(0, 4), dim) != dim).any())
        self.assertTrue((self.engine.run(self.shaped(1, 0), dim) == dim).all())
        # The full scene: the bright cores still glow, and less of the picture changes.
        packed = to_packed(rgb)
        whole = self.engine.run(self.engine.config(0, 4), packed)
        cores = self.engine.run(self.shaped(1, 0), packed)
        self.assertTrue((cores != packed).any(), 'the cores glow')
        self.assertLess((cores != packed).mean(), (whole != packed).mean())

    def test_spread_sets_the_veil_size(self):
        packed = to_packed(load(HERE/'fixtures/synthetic.png'))
        base = self.engine.config(1, 4)
        for spread, q8 in ((0, 256), (1, 154), (2, 410)):
            c = self.shaped(0, spread, kind=1)
            self.assertEqual(list(c.sigma), [v * q8 >> 8 for v in base.sigma])
        small, large = (self.engine.run(self.shaped(0, k, kind=1), packed) for k in (1, 2))
        self.assertTrue((small != large).any())


if __name__ == '__main__':
    unittest.main()
