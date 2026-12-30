"""Compile the real integer C pipeline for the host, without an emulator.

extract_row.S is replaced by extract_row.c, the C row AArch64 bodies compile;
clip8 uses the portable C branch rather than ARM USAT. Pointer validation uses the host's pointer width.
This checks C arithmetic, not ARM execution, cache behavior or camera timing.
"""
import ctypes as ct
from pathlib import Path

import numpy as np
from decomp.mods.lib.halation.tests import oracle

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
ROOT = HERE.parents[4]
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

U32, U16, U8 = ct.c_uint, ct.c_ushort, ct.c_ubyte


class Config(ct.Structure):
    _fields_ = [(f, U32) for f in oracle.Config.__dataclass_fields__]


class Tables(ct.Structure):
    _fields_ = [('ready', U32), ('extract', U32*256), ('linear', U16*512),
                ('pool', U16*256), ('weight', U16*256), ('tint', (ct.c_short*2)*65),
                ('add', (U8*256)*256), ('config', Config)]


class Raster(ct.Structure):
    _fields_ = [('data', ct.POINTER(U8)), ('width', U32), ('height', U32), ('stride', U32)]


class Workspace(ct.Structure):
    _fields_ = [('plane', ct.POINTER(U16)*4), ('cells', U32),
                ('columns', ct.POINTER(U32)), ('column_capacity', U32)]


class CellPlanes(ct.Structure):
    _fields_ = [('excess', ct.POINTER(U16)), ('linear', ct.POINTER(U16)),
                ('columns', U32), ('rows', U32), ('cell', U32)]


def build(half=1, even=0):
    """FM_HALATION_HALF 1: the X30's build (config.half and its kernel, the bounded mask, compositing by row
    bands); 0: every other body's (the plain mask and compositing, which ignores config.half; no band entry points).
    even: FM_HALATION_EVEN, the X-T4's light."""
    flags = ('-fPIC', '-O2', '-fno-strict-aliasing', '-Wall', '-Wextra', '-Werror', f'-DFM_HALATION_HALF={half}',
             *([f'-DFM_HALATION_EVEN={even}'] if even else []))
    includes = (LIB/'include', LIB.parent/'color/include')
    objects = tuple(HostObject(source, flags, includes, optional_warnings=False)
                    for source in (LIB/'halation.c', LIB/'disc.c', LIB/'setting.c', LIB/'arch/aarch64/extract_row.c',
                                   HERE/'fixture/extract_row_scalar.c'))
    name = ('halation' if half else 'halation-plain') + ('-even' if even else '')
    library = HostBuilder(ROOT, cc='cc').build_library(HostLink(name, objects))
    dll = ct.CDLL(str(library))
    dll.x70_halo_zoom_scale.argtypes, dll.x70_halo_zoom_scale.restype = [U32]*4, U32
    signatures = dict(prepare=[ct.POINTER(Config), ct.POINTER(Tables)],
                      setting_config=[U32, U32, U32, U32, ct.POINTER(Config)])
    common = [ct.POINTER(Raster), ct.POINTER(Tables), ct.POINTER(Workspace)]
    signatures.update(extract=common+[U32, U32, ct.POINTER(U32)], mask=common,
                      composite=common+[U32, U32], process=common+[ct.POINTER(U32)],
                      map_cells=[ct.POINTER(CellPlanes), U32, U32, ct.POINTER(CellPlanes), U32, U32],
                      measure_draft=[ct.POINTER(U8), U32, U32, U32, ct.POINTER(Tables), ct.POINTER(Workspace),
                                     ct.POINTER(U32), U32, U32, U32])
    if half:
        signatures.update(composite_rows=common+[U32, U32, ct.POINTER(U8), U32, U32, ct.POINTER(U32)],
                          lit_bounds=common+[ct.POINTER(U32)])
    for name, args in signatures.items():
        f = getattr(dll, 'x70_halo_'+name)
        f.argtypes, f.restype = args, ct.c_int
    dll.FM_Disc_bytes.argtypes = (U32, U32)
    dll.FM_Disc_analyze.argtypes = (ct.POINTER(Raster), U32, ct.c_void_p, U32)
    dll.FM_Disc_render.argtypes = (ct.POINTER(Raster), ct.c_void_p, U32, U32)
    dll.FM_Disc_render.restype = None
    return dll


class Engine:
    def __init__(self, dll):
        self.dll = dll
        self.tables = Tables()

    def setting(self, strength, color, size, width):
        config = Config()
        assert self.dll.x70_halo_setting_config(strength, color, size, width, ct.byref(config)) == 0
        return oracle.Config(*(getattr(config, f) for f, _ in Config._fields_))

    def prepare(self, config):
        c = Config(*config.words())
        assert self.dll.x70_halo_prepare(ct.byref(c), ct.byref(self.tables)) == 0
        t = {name: np.ctypeslib.as_array(getattr(self.tables, name)).astype(np.int64)
             for name in ('extract', 'linear', 'pool', 'weight', 'tint', 'add')}
        t['linear'] = t['linear'][:511]
        return t

    def run(self, packed, config, padding=0, split=None, light=None):
        """Run all stages or composite an injected light plane; assert row/end guards."""
        t = self.prepare(config)
        h, pairs, _ = packed.shape
        stride = pairs*4+padding
        raster = np.full(h*stride+64, 0xa7, np.uint8)
        rows = raster[:h*stride].reshape(h, stride)
        rows[:, :pairs*4] = packed.reshape(h, pairs*4)
        descriptor = Raster(raster.ctypes.data_as(ct.POINTER(U8)), pairs*2, h, stride)
        r = config.reduction
        mw, mh = (pairs*2+r-1)//r, (h+r-1)//r
        planes = [(U16*(mw*mh))() for _ in range(4)]
        columns, accumulators = (U32*mw)(), (U32*(2*mw))()
        workspace = Workspace((ct.POINTER(U16)*4)(*planes), mw*mh, columns, mw)
        args = (ct.byref(descriptor), ct.byref(self.tables), ct.byref(workspace))
        if light is not None:
            assert light.shape == (mh, mw)
            np.ctypeslib.as_array(planes[2])[:] = light.ravel()
        elif not split:
            assert self.dll.x70_halo_process(*args, accumulators) >= 0
        else:
            for first, count in ((0, split[0]), (split[0], mh-split[0])):
                assert self.dll.x70_halo_extract(*args, first, count, accumulators) == 0
            assert self.dll.x70_halo_mask(*args) >= 0
        if light is not None or split:
            cut = split[1] if split else mh+1
            for first, count in ((0, cut), (cut, mh+1-cut)):
                assert self.dll.x70_halo_composite(*args, first, count) >= 0
        assert np.all(rows[:, pairs*4:] == 0xa7) and np.all(raster[h*stride:] == 0xa7)
        return rows[:, :pairs*4].reshape(packed.shape).copy(), t

    def workspace(self, packed, config, padding=0, scratch=None):
        """The raster (0xa7 after each row and at the end), its descriptor and a workspace; `scratch` fills
        planes 2 and 3 first. Returns (owned buffers, the stage arguments, (mw, mh), the raster's rows)."""
        h, pairs, _ = packed.shape
        stride = pairs*4+padding
        raster = np.full(h*stride+64, 0xa7, np.uint8)
        rows = raster[:h*stride].reshape(h, stride)
        rows[:, :pairs*4] = packed.reshape(h, pairs*4)
        descriptor = Raster(raster.ctypes.data_as(ct.POINTER(U8)), pairs*2, h, stride)
        r = config.reduction
        mw, mh = (pairs*2+r-1)//r, (h+r-1)//r
        planes = [(U16*(mw*mh))() for _ in range(4)]
        if scratch is not None:
            for k in (2, 3):
                np.ctypeslib.as_array(planes[k])[:] = scratch
        columns, accumulators = (U32*mw)(), (U32*(2*mw))()
        workspace = Workspace((ct.POINTER(U16)*4)(*planes), mw*mh, columns, mw)
        owned = dict(raster=raster, descriptor=descriptor, planes=planes, columns=columns,
                     accumulators=accumulators, workspace=workspace)
        return owned, (ct.byref(descriptor), ct.byref(self.tables), ct.byref(workspace)), (mw, mh), rows

    def mask(self, packed, config, scratch=None):
        """Extraction and the mask: (the cell light, plane 2, as an (mh, mw) array; the mask's return)."""
        self.prepare(config)
        owned, args, (mw, mh), _ = self.workspace(packed, config, scratch=scratch)
        assert self.dll.x70_halo_extract(*args, 0, mh, owned['accumulators']) == 0
        lit = self.dll.x70_halo_mask(*args)
        return np.ctypeslib.as_array(owned['planes'][2]).reshape(mh, mw).astype(np.int64), lit

    def extraction(self, packed, config, padding=0):
        """x70_halo_extract's cell planes for a packed raster: (excess, linear) as rows x cols int64 arrays."""
        self.prepare(config)
        owned, args, (mw, mh), _ = self.workspace(packed, config, padding=padding)
        assert self.dll.x70_halo_extract(*args, 0, mh, owned['accumulators']) == 0
        return (np.ctypeslib.as_array(owned['planes'][0]).reshape(mh, mw).astype(np.int64).copy(),
                np.ctypeslib.as_array(owned['planes'][1]).reshape(mh, mw).astype(np.int64).copy())

    def map_cells(self, excess, linear, cell, width, height, target_cell, target_width, target_height):
        """x70_halo_map_cells: average cell planes (rows x cols) onto a target raster's cell grid."""
        rows, cols = excess.shape
        rows2, cols2 = (target_height + target_cell - 1)//target_cell, (target_width + target_cell - 1)//target_cell
        src_e = np.ascontiguousarray(excess, dtype=np.uint16)
        src_l = np.ascontiguousarray(linear, dtype=np.uint16)
        dst_e = np.zeros((rows2, cols2), np.uint16)
        dst_l = np.zeros((rows2, cols2), np.uint16)
        a = CellPlanes(src_e.ctypes.data_as(ct.POINTER(U16)), src_l.ctypes.data_as(ct.POINTER(U16)),
                       cols, rows, cell)
        b = CellPlanes(dst_e.ctypes.data_as(ct.POINTER(U16)), dst_l.ctypes.data_as(ct.POINTER(U16)),
                       cols2, rows2, target_cell)
        assert self.dll.x70_halo_map_cells(ct.byref(a), width, height, ct.byref(b), target_width, target_height) == 0
        return dst_e.astype(np.int64), dst_l.astype(np.int64)

    def mask_planes(self, config, excess, linear, width, height):
        """x70_halo_mask from ready cell planes (the draft's mapped planes), without reading pixels."""
        self.prepare(config)
        r = config.reduction
        cols, rows = (width + r - 1)//r, (height + r - 1)//r
        assert excess.shape == (rows, cols) and linear.shape == (rows, cols)
        raw = np.zeros(height*width*2 + 64, np.uint8)
        raster = Raster(raw.ctypes.data_as(ct.POINTER(U8)), width, height, width*2)
        planes = [(U16*(cols*rows))() for _ in range(4)]
        np.ctypeslib.as_array(planes[0])[:] = excess.astype(np.uint16).ravel()
        np.ctypeslib.as_array(planes[1])[:] = linear.astype(np.uint16).ravel()
        columns = (U32*cols)()
        workspace = Workspace((ct.POINTER(U16)*4)(*planes), cols*rows, columns, cols)
        lit = self.dll.x70_halo_mask(ct.byref(raster), ct.byref(self.tables), ct.byref(workspace))
        assert lit >= 0
        return np.ctypeslib.as_array(planes[2]).reshape(rows, cols).astype(np.int64).copy(), lit

    def mapped_mask(self, source, source_config, target_config, target_width, target_height):
        """The draft's measured path: extract the source at its own geometry, map its planes onto the
        target's cell grid, then mask on those planes. Returns (light, lit)."""
        height, pairs, _ = source.shape
        width = pairs*2
        self.prepare(source_config)
        owned, args, (sw, sh), _ = self.workspace(source, source_config)
        assert self.dll.x70_halo_extract(*args, 0, sh, owned['accumulators']) == 0
        excess = np.ctypeslib.as_array(owned['planes'][0]).reshape(sh, sw).astype(np.int64).copy()
        linear = np.ctypeslib.as_array(owned['planes'][1]).reshape(sh, sw).astype(np.int64).copy()
        dst_e, dst_l = self.map_cells(excess, linear, source_config.reduction, width, height,
                                      target_config.reduction, target_width, target_height)
        return self.mask_planes(target_config, dst_e, dst_l, target_width, target_height)

    def bands(self, packed, config, band_rows, padding=0, copy=False, lanes=None):
        """All stages, compositing only lit_bounds' rectangle in bands of `band_rows` rows from its top
        (x70_halo_composite_rows): in place, or (copy) each band in a copy of its rectangle's rows (0x5c
        between them) copied back. `lanes`: per band, in the order the bands run, (band, lane) with each
        lane's own walks (as two cores meeting); None: in order on one lane. Returns (the raster, the
        bounds or None, the tile pieces)."""
        self.prepare(config)
        owned, args, (mw, mh), rows = self.workspace(packed, config, padding)
        h, pairs, _ = packed.shape
        stride = rows.shape[1]
        assert self.dll.x70_halo_extract(*args, 0, mh, owned['accumulators']) == 0
        assert self.dll.x70_halo_mask(*args) >= 0
        bounds, pieces, found = (U32*4)(), 0, None
        walks = [(U32*((672+(mw+1)*256)//4))() for _ in range(2)]
        if self.dll.x70_halo_lit_bounds(*args, bounds) > 0:
            x0, y0, x1, y1 = found = tuple(bounds)
            starts = list(range(y0, y1, band_rows))
            order = lanes(len(starts)) if lanes else [(k, 0) for k in range(len(starts))]
            assert sorted(k for k, _ in order) == list(range(len(starts)))
            for k, lane in order:
                y = starts[k]
                count = min(band_rows, y1-y)
                kept = ct.cast(walks[lane], ct.POINTER(U32))
                if copy:
                    band = np.full(count*stride+32, 0x5c, np.uint8)
                    lines = band[:count*stride].reshape(count, stride)
                    lines[:, :(x1-x0)*2] = rows[y:y+count, x0*2:x1*2]
                    n = self.dll.x70_halo_composite_rows(*args, y, count, band.ctypes.data_as(ct.POINTER(U8)), x0, x1,
                                                         kept)
                    assert np.all(lines[:, (x1-x0)*2:] == 0x5c) and np.all(band[count*stride:] == 0x5c)
                    rows[y:y+count, x0*2:x1*2] = lines[:, :(x1-x0)*2]
                else:
                    at = ct.cast(owned['raster'].ctypes.data+y*stride+x0*2, ct.POINTER(U8))
                    n = self.dll.x70_halo_composite_rows(*args, y, count, at, x0, x1, kept)
                assert n >= 0, (y, count, n)
                pieces += n
        assert np.all(rows[:, pairs*4:] == 0xa7) and np.all(owned['raster'][h*stride:] == 0xa7)
        return rows[:, :pairs*4].reshape(packed.shape).copy(), found, pieces
