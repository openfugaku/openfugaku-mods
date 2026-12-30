"""Isolated ARM halation kernels checked against the host pipeline.

The same C and ARM sources used on EXR II run on synthetic rasters in an
ARM routine harness. This covers the regular and X30 half-resolution
kernels, split tile rows, row bands with separate walks, and sparse masks.
"""
import ctypes as ct
import dataclasses
import struct
import unittest

import numpy as np

from decomp.mods.lib.halation.tests import halation_host, halation_scenes
from decomp.mods.lib.tests.arm_routine import ArmRoutine, BASE, ROOT
from decomp.mods.lib.tests.modtest import require_toolchain
from decomp.tools import mod, mod_ninja_probe as probe
from toolchains import arm_runtime

DRAM = 0x00400000                     # below the routine harness's scratch range
REGION = BASE, 0x10000
BOUNDED_MASK_LIMIT = 3_800_000          # 3.60 M measured (the bounded mask, kit 98)
PADDING = 12


def scene(width, height):
    """A dark noisy field with point lights, a lamp, a tilted bright edge and color."""
    rng = np.random.default_rng(5)
    yy, xx = np.mgrid[0:height, 0:width]
    y = np.clip(rng.normal(20, 2, (height, width)), 0, 255)
    for cx, cy, r in ((width//5, height//4, 2), (width//2, height//3, 9), (4*width//5, 2*height//3, 4)):
        y[np.hypot(xx-cx, yy-cy) <= r] = 255
    y[(xx-width//3)*0.2+(yy-2*height//3) > 0] = np.maximum(y[(xx-width//3)*0.2+(yy-2*height//3) > 0], 250)
    luma = np.rint(y).astype(np.uint8)
    cb = np.clip(128+(xx-width//2)//8, 0, 255).astype(np.uint8)
    return halation_scenes.pack(luma, cb, 255-cb)


class HalationArm(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        require_toolchain()
        cls.host = halation_host.Engine(halation_host.build())
        cls.kernels = {half: cls.build_kernel(half) for half in (False, True)}

    @staticmethod
    def build_kernel(half):
        entries = ('prepare', 'extract', 'composite', 'lit_bounds',
                   'composite_rows', 'mask_source', 'spread', 'mask_light')
        request = probe.Request(
            libraries=('halation',), region=REGION, archive=str(arm_runtime.archive()),
            extern=tuple('x70_halo_' + name for name in entries),
            options=(('lib-halation', (('FM_HALATION_HALF', int(half)),)),),
        )
        build = probe.build(request, root=ROOT / 'out/tests/halation-arm-probe')
        elf = mod.read_elf((build / 'mods.elf').read_bytes())
        symbols = {name: symbol['value'] for name, symbol in elf['symbols'].items()}
        code, _ = mod.region_image(elf, *REGION)
        return code, symbols

    def fixture(self, half=False):
        routine = ArmRoutine()
        routine.code, routine.symbols = self.kernels[half]
        routine.setUp()
        self.addCleanup(routine.tearDown)
        return routine

    def call(self, f, name, args, budget=2_000_000_000):
        r = f.h.call(f.symbols[name], args, max_instructions=budget, inject_interrupts=False)
        self.assertTrue(r['returned'] and r['failure'] is None, (name, r['failure']))
        return r['return_value']

    def arm(self, config, packed, split, half=False, bands=0):
        """All stages on the emulated CPU; compositing in two tile-row ranges, or (bands) by
        x70_halo_composite_rows over x70_halo_lit_bounds' rectangle in bands of that many rows, alternating
        between two lanes' walks."""
        h, pairs, _ = packed.shape
        r = config.reduction
        mw, mh = (pairs*2+r-1)//r, (h+r-1)//r
        at, layout = DRAM, {}
        stride = pairs*4+PADDING
        for name, n in (('config', 128), ('tables', ct.sizeof(halation_host.Tables)), ('data', h*stride+64),
                        ('planes', 4*(mw*mh*2+32)), ('columns', mw*4), ('accumulators', mw*8), ('raster', 16),
                        ('workspace', 28), ('bounds', 16), ('walks', 2*(672+(mw+1)*256)), ('spreads', 64)):
            layout[name], at = at, (at+n+31) & ~31
        planes = [layout['planes']+k*((mw*mh*2+31) & ~31) for k in range(4)]
        f = self.fixture(half)
        rows = np.full((h, stride), 0xa7, np.uint8)
        rows[:, :pairs*4] = packed.reshape(h, pairs*4)
        f.h.write(layout['data'], rows.tobytes()+b'\xa7'*64)
        f.h.write(layout['config'], bytes(halation_host.Config(*config.words())))
        self.assertEqual(self.call(f, 'x70_halo_prepare', (layout['config'], layout['tables'])), 0)
        f.h.write(layout['raster'], struct.pack('<4I', layout['data'], pairs*2, h, stride))
        f.h.write(layout['workspace'], struct.pack('<7I', *planes, mw*mh, layout['columns'], mw))
        args = (layout['raster'], layout['tables'], layout['workspace'])
        self.assertEqual(self.call(f, 'x70_halo_extract', args+(0, mh, layout['accumulators'])), 0)
        self.assertGreater(self.mask(f, layout, planes), 0)
        if not bands:
            for first, count in ((0, split), (split, mh+1-split)):
                self.assertLess(self.call(f, 'x70_halo_composite', args+(first, count)), 0x80000000)
        else:
            self.assertGreater(self.call(f, 'x70_halo_lit_bounds', args+(layout['bounds'],)), 0)
            x0, y0, x1, y1 = struct.unpack('<4I', f.h.read(layout['bounds'], 16))
            walks = (layout['walks'], layout['walks']+((672+(mw+1)*256+31) & ~31))
            for at in walks:
                f.h.write(at, bytes(16))
            for k, y in enumerate(range(y0, y1, bands)):
                count = min(bands, y1-y)
                self.assertLess(self.call(f, 'x70_halo_composite_rows', args+(y, count, layout['data']+y*stride+x0*2,
                                                                               x0, x1, walks[(k//3) & 1])), 0x80000000)
        out = np.frombuffer(f.h.read(layout['data'], h*stride+64), np.uint8)
        self.assertTrue((out[h*stride:] == 0xa7).all() and (out[:h*stride].reshape(h, stride)[:, pairs*4:] == 0xa7).all(),
                        'nothing outside the raster')
        return out[:h*stride].reshape(h, stride)[:, :pairs*4].reshape(h, pairs, 4)

    def mask(self, f, layout, planes):
        """x70_halo_mask (not linked: the mod runs its steps): the source, the red into plane 1, the halo into
        plane 3, the core in place in plane 0 (temporary plane 2), the light."""
        args = (layout['raster'], layout['tables'], layout['workspace'])
        status = self.call(f, 'x70_halo_mask_source', args+(layout['spreads'],))
        if status <= 0:
            return status
        core, halo, red = 0, 1, 2                     # X70_HALO_SPREAD_*
        for which, dst in ((red, planes[1]), (halo, planes[3]), (core, planes[0])):
            self.call(f, 'x70_halo_spread', (layout['spreads'], which, planes[0], dst, planes[2], layout['columns']))
        return self.call(f, 'x70_halo_mask_light', (layout['tables'], layout['workspace'], layout['spreads'],
                                                    planes[0], planes[3], planes[1]))

    def test_the_arm_build_gives_the_c_bytes(self):
        for strength, color, reduction, scale, size in ((4, 0, 16, 0, (144, 80)), (3, 2, 12, 273, (156, 77)),
                                                       (4, 1, 8, 287, (120, 58)), (1, 0, 16, 0, (146, 81))):
            config = dataclasses.replace(self.host.setting(strength, color, halation_host.oracle.LARGE, size[0]), reduction=reduction,
                                         scale=scale)
            packed = scene(*size)
            mh = (size[1]+reduction-1)//reduction
            with self.subTest(strength=strength, color=color, cells=reduction):
                expected, _ = self.host.run(packed, config, padding=PADDING, split=(mh, mh//2+1))
                got = self.arm(config, packed, mh//2+1)
                self.assertTrue(np.array_equal(got, expected), f'{int((got != expected).sum())} bytes differ')
                self.assertTrue((got != packed).any())

    def test_the_half_resolution_kernel_gives_the_c_bytes(self):
        """FM_HALATION_HALF (the X30's HALATION SPEED): x70_halo_band_half (FAST, the pre-merge smoothstep look)
        for config.half 1, and x70_halo_tile in the same build for half 0, against the host build."""
        self.assertIn('x70_halo_band_half', self.kernels[True][1])
        for strength, color, reduction, scale, size, half in ((4, 0, 16, 0, (144, 80), 1),
                                                              (3, 2, 12, 273, (156, 77), 1),
                                                              (4, 1, 8, 287, (120, 58), 1),
                                                              (4, 0, 16, 0, (146, 81), 0)):
            config = dataclasses.replace(self.host.setting(strength, color, halation_host.oracle.LARGE, size[0]),
                                         reduction=reduction, scale=scale, min_code=5 * half, half=half)
            packed = scene(*size)
            mh = (size[1]+reduction-1)//reduction
            with self.subTest(strength=strength, color=color, cells=reduction, half=half):
                expected, _ = self.host.run(packed, config, padding=PADDING, split=(mh, mh//2+1))
                got = self.arm(config, packed, mh//2+1, half=True)
                self.assertTrue(np.array_equal(got, expected), f'{int((got != expected).sum())} bytes differ')
                self.assertTrue((got != packed).any())

    def test_compositing_by_row_bands_gives_the_c_bytes(self):
        """Two-core compositing, on every body's build and the X30's (FM_HALATION_HALF): x70_halo_composite_rows in
        2-, 5- (odd starts) and 8-row bands of x70_halo_lit_bounds' rectangle, its walks kept per lane, gives the
        host build's bytes."""
        cases = ((0, 16, 0, (144, 80), 2), (2, 12, 273, (156, 77), 5),
                 (1, 8, 287, (120, 58), 8))
        for half in (False, True):
            self.row_bands(half, cases)

    def row_bands(self, half, cases):
        for color, reduction, scale, size, rows in cases:
            fast = half and rows != 8
            config = dataclasses.replace(self.host.setting(4, color, halation_host.oracle.LARGE, size[0]),
                                         reduction=reduction, scale=scale, min_code=5 * fast, half=fast)
            packed = scene(*size)
            with self.subTest(color=color, cells=reduction, half=half, fast=fast, rows=rows):
                expected, _ = self.host.run(packed, config, padding=PADDING)
                got = self.arm(config, packed, 0, half=half, bands=rows)
                self.assertTrue(np.array_equal(got, expected), f'{int((got != expected).sum())} bytes differ')
                self.assertTrue((got != packed).any())

    def cells(self, width=4896, height=3264, lights=(), window=None):
        """A fixture whose workspace holds a frame's extracted cells (the host build extracts them): a dark
        room (luma 20) with clipped `lights` (cell x, y, radius) and a clipped `window` (cells x0, y0, x1, y1)."""
        config = self.host.setting(3, 0, halation_host.oracle.LARGE, width)     # MEDIUM, SIZE LARGE
        r = config.reduction
        y = np.full((height, width), 20, np.uint8)
        yy, xx = np.ogrid[:height, :width]
        for cx, cy, radius in lights:
            y[np.hypot(xx-(cx*r+r//2), yy-(cy*r+r//2)) <= radius*r] = 255
        if window:
            x0, y0, x1, y1 = window
            y[y0*r:y1*r, x0*r:x1*r] = 255
        packed = halation_scenes.pack(y, np.full_like(y, 128), np.full_like(y, 128))
        self.host.prepare(config)
        owned, host_args, (mw, mh), _ = self.host.workspace(packed, config)
        self.assertEqual(self.host.dll.x70_halo_extract(*host_args, 0, mh, owned['accumulators']), 0)
        excess, luma = (np.ctypeslib.as_array(owned['planes'][k]).copy() for k in (0, 1))
        at, layout = DRAM, {}
        plane = (mw*mh*2+31) & ~31
        for name, n in (('config', 128), ('tables', ct.sizeof(halation_host.Tables)), ('planes', 5*plane),
                        ('columns', 2*mw*4), ('raster', 16), ('workspace', 28), ('spreads', 64)):
            layout[name], at = at, (at+n+31) & ~31
        planes = [layout['planes']+k*plane for k in range(5)]
        f = self.fixture()
        f.h.write(layout['config'], bytes(halation_host.Config(*config.words())))
        self.assertEqual(self.call(f, 'x70_halo_prepare', (layout['config'], layout['tables'])), 0)
        f.h.write(layout['raster'], struct.pack('<4I', at, width, height, width*2))    # never read; after the rest
        f.h.write(layout['workspace'], struct.pack('<7I', *planes[:4], mw*mh, layout['columns'], mw))
        f.h.write(planes[0], excess.tobytes())
        f.h.write(planes[1], luma.tobytes())
        return f, layout, planes, (mw, mh)

    def light(self, f, planes, cells):
        mw, mh = cells
        return np.frombuffer(f.h.read(planes[2], mw*mh*2), np.uint16).reshape(mh, mw)

    def test_the_two_core_spreads_give_the_masks_light(self):
        """The mask in steps as the halation mod runs it on two cores: core 1 spreads the halo from plane 0 into
        a fifth plane and the red in place in plane 0 (temporary plane 1, its own column sums); CPU0 spreads the
        core in place in its copy of plane 0 in plane 3 (temporary plane 2). x70_halo_mask_light then gives
        x70_halo_mask's light, on lamps, a window and both."""
        scenes = {'lamps': dict(lights=((40, 50, 1), (200, 120, 3), (290, 190, 2))),
                  'window': dict(window=(160, 50, 250, 120)),
                  'both': dict(lights=((20, 30, 2),), window=(100, 100, 180, 160))}
        for name, scene in scenes.items():
            with self.subTest(scene=name):
                f, layout, planes, cells = self.cells(**scene)
                args = (layout['raster'], layout['tables'], layout['workspace'])
                lit = self.mask(f, layout, planes)
                self.assertGreater(lit, 0)
                whole = self.light(f, planes, cells).copy()
                f, layout, planes, cells = self.cells(**scene)
                self.assertEqual(self.call(f, 'x70_halo_mask_source', args+(layout['spreads'],)), 1)
                x0, x1, y0, y1, stride, _ = struct.unpack('<6I', f.h.read(layout['spreads'], 24))
                for y in range(y0, y1):
                    at = (y*stride+x0)*2
                    f.h.write(planes[3]+at, f.h.read(planes[0]+at, (x1-x0)*2))
                core1_columns = layout['columns']+cells[0]*4
                halo, red, core = 1, 2, 0                     # X70_HALO_SPREAD_*
                self.call(f, 'x70_halo_spread', (layout['spreads'], halo, planes[0], planes[4], planes[1], core1_columns))
                self.call(f, 'x70_halo_spread', (layout['spreads'], red, planes[0], planes[0], planes[1], core1_columns))
                self.call(f, 'x70_halo_spread', (layout['spreads'], core, planes[3], planes[3], planes[2], layout['columns']))
                self.assertEqual(self.call(f, 'x70_halo_mask_light', (layout['tables'], layout['workspace'], layout['spreads'],
                                                                      planes[3], planes[4], planes[0])), lit)
                got = self.light(f, planes, cells)
                self.assertTrue(np.array_equal(got, whole), f'{int((got != whole).sum())} cells differ')

    def test_a_sparse_frame_masks_only_around_its_lights(self):
        """Guard for the EXR II bodies' arm32 mask (X-E2S camera kit 98): the surround, the spreads and the
        light run only inside the box of cells that can glow, so a full-size frame with one small lamp costs
        a small part of a whole-frame mask."""
        f, layout, planes, cells = self.cells(lights=((150, 100, 1),))
        counted, call = [], f.h.call
        def counting(entry, args, **options):
            r = call(entry, args, **options)
            counted.append(r['instructions'])
            return r
        f.h.call = counting
        self.assertGreater(self.mask(f, layout, planes), 0)
        self.assertLess(sum(counted), BOUNDED_MASK_LIMIT,
                        f"{sum(counted)}: the whole-frame mask took 57.1 M on a sparse 4896 x 3264 lamp")


if __name__ == '__main__':
    unittest.main()
