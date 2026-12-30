"""Bit-exact compiled C checks that require no native emulator or camera."""
import ctypes as ct
import dataclasses
import unittest

import numpy as np

from decomp.mods.lib.halation.tests import halation_host
from decomp.mods.lib.halation.tests import oracle
from decomp.mods.lib.halation.tests import halation_scenes
from decomp.mods.lib.halation.tests import acceptance


def test_red_disc():
    """Reference pairs from Fuji Xcape 8a8e7682 tools/cine/cine_ref.py apply, cell 24, step 6."""
    dll = halation_host.build(0)
    source = np.full((308, 240), 0x80802222, dtype='<u4')
    source[118:146, 84:104] = 0x8080ffff
    source[12:62, :34] = 0x8080efef
    source[-53:-22, -34:] = 0x7088f7fa
    references = (
        ((121, 121, 87, 214), (72, 70, 107, 182), (78, 80, 103, 189)),
        ((137, 138, 85, 210), (88, 87, 99, 197), (95, 98, 95, 204)),
        ((150, 152, 87, 201), (101, 99, 93, 206), (111, 114, 88, 212)),
    )
    size = dll.FM_Disc_bytes(480, 308)
    assert 0 < dll.FM_Disc_bytes(7728, 5152) < 282000
    assert not dll.FM_Disc_bytes(479, 308)
    work = ct.create_string_buffer(size)
    raw = np.full((308, 971), 93, dtype=np.uint8)
    pixels = raw[:, 3:963]
    frame = halation_host.Raster(pixels.ctypes.data_as(ct.POINTER(halation_host.U8)), 480, 308, 971)
    for tier, expected in enumerate(references, start=1):
        for band in (308, 19):
            pixels[:] = source.view(np.uint8)
            assert dll.FM_Disc_analyze(ct.byref(frame), tier, work, size) > 0
            np.testing.assert_array_equal(pixels, source.view(np.uint8))
            for top in range(0, 308, band):
                dll.FM_Disc_render(ct.byref(frame), work, top, min(band, 308 - top))
            for (y, x), pair in zip(((154, 80), (11, 35), (281, 195)), expected):
                np.testing.assert_array_equal(pixels[y, 4*x:4*x+4], pair)
            np.testing.assert_array_equal(pixels[10, 952:956], [34, 34, 128, 128])
            assert np.all(raw[:, :3] == 93) and np.all(raw[:, 963:] == 93)
            if band == 308:
                whole = pixels.copy()
            else:
                np.testing.assert_array_equal(pixels, whole)
    pixels[:] = 0
    assert dll.FM_Disc_analyze(ct.byref(frame), 1, work, size) == 0
    assert dll.FM_Disc_analyze(ct.byref(frame), 1, work, size-1) < 0
    assert dll.FM_Disc_analyze(ct.byref(frame), 4, work, size) < 0
    assert dll.FM_Disc_analyze(ct.byref(frame), 1, raw.ctypes.data, size) < 0
    assert not pixels.any()


def target(width, height):
    rng = np.random.default_rng(37)
    y = rng.integers(10, 35, (height, width), dtype=np.uint8)
    y[height//3:height//2, width//3:width//2] = 255
    y[4:7, 8:12] = 255
    chroma = rng.integers(80, 180, (height, width), dtype=np.uint8)
    return halation_scenes.pack(y, chroma, 255-chroma)


def glow_width(actual, packed):
    """The glow's RMS distance from its own centroid (light added, any amount)."""
    glow = np.maximum(halation_scenes.luma(actual).astype(float)-halation_scenes.luma(packed).astype(float), 0)
    yy, xx = np.mgrid[:glow.shape[0], :glow.shape[1]]
    cy, cx = (glow*yy).sum()/glow.sum(), (glow*xx).sum()/glow.sum()
    return float(np.sqrt((glow*((yy-cy)**2+(xx-cx)**2)).sum()/glow.sum()))


def lights(width, height, spots, seed=3):
    """A dark noisy field with clipped discs (x, y, radius) and varied chroma."""
    rng = np.random.default_rng(seed)
    yy, xx = np.mgrid[0:height, 0:width]
    y = np.clip(rng.normal(18, 3, (height, width)), 0, 255)
    for cx, cy, r in spots:
        y[np.hypot(xx-cx, yy-cy) <= r] = 255
    chroma = rng.integers(96, 160, (height, width), dtype=np.uint8)
    return halation_scenes.pack(np.rint(y).astype(np.uint8), chroma, 255-chroma)


def placements(width, height):
    """Lights in the middle, at each edge and corner, far apart, and one filling most of the frame."""
    w, h = width, height
    return {'middle': [(w//2, h//2, 3)], 'top left': [(1, 1, 2)], 'bottom right': [(w-2, h-2, 2)],
            'left edge': [(0, h//2, 3)], 'top and bottom': [(w//3, 0, 2), (2*w//3, h-1, 4)],
            'far apart': [(3, 3, 2), (w-4, h-4, 2)], 'large': [(w//2, h//2, min(w, h)//3)]}


class HostTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.engine = halation_host.Engine(halation_host.build())
        cls.plain = halation_host.Engine(halation_host.build(half=0))     # every other body's mask and compositing

    def test_extract_row_matches_scalar(self):
        engine = self.plain
        config = engine.setting(2, 0, oracle.LARGE, 7728)
        engine.prepare(config)
        table = engine.tables.extract
        u32 = halation_host.U32
        ptr = ct.POINTER(u32)
        wide = engine.dll.x70_halo_extract_row
        scalar = engine.dll.halation_extract_row_scalar
        for extract in (wide, scalar):
            extract.argtypes = [ptr, ptr, ptr, u32, u32, ptr]
            extract.restype = None

        rng = np.random.default_rng(403)
        # Exercise all four 8-byte slots in a 32-byte line and each slot's
        # 4-byte-aligned midpoint. The latter requires a scalar first word.
        for offset in range(0, 32, 4):
            for luma in ("random", "dark", "clipped"):
                for words in rng.permutation(np.tile(np.arange(33), 2)):
                    cells = int(rng.integers(1, 33))
                    storage = np.empty(cells * words * 4 + 63, dtype=np.uint8)
                    start = (-storage.ctypes.data % 32) + offset
                    row = storage[start:start + max(1, cells * words) * 4].reshape(-1, 4)[:cells * words]
                    row[:] = rng.integers(0, 256, row.shape, dtype=np.uint8)
                    if luma == "dark":
                        row[:, :2] = rng.integers(0, 128, row[:, :2].shape, dtype=np.uint8)
                    elif luma == "clipped":
                        row[:, :2] = 255
                    assert row.ctypes.data % 32 == offset
                    initial = rng.integers(0, 2**32, (2, cells), dtype=np.uint32)
                    expected = initial.copy()
                    actual = initial.copy()
                    for extract, (excess, base) in ((scalar, expected), (wide, actual)):
                        extract(row.ctypes.data_as(ptr), excess.ctypes.data_as(ptr),
                                base.ctypes.data_as(ptr), cells, int(words), table)
                    np.testing.assert_array_equal(
                        actual, expected, err_msg=f"{offset=}, {luma=}, {words=}, {cells=}")

    def test_all_settings_tables_and_pixels_are_bit_exact(self):
        e = self.engine
        for width in (2, 720, 1440, 1442, 4896, 8192):
            for s in range(5):
                for color in range(3):
                    for size in range(3):
                        config = e.setting(s, color, size, width)
                        self.assertEqual(config, oracle.setting(s, color, size, width))
                        oracle.check_tables(e.prepare(config), config)
        packed = target(130, 97)
        for color in range(3):
            previous = None
            for s in range(5):
                config = e.setting(s, color, oracle.LARGE, 130)
                actual, t = e.run(packed, config, padding=12)
                expected, _ = oracle.process(packed, config, t, (t['add'], t['tint']))
                np.testing.assert_array_equal(actual, expected)
                if previous is not None:
                    self.assertTrue((halation_scenes.luma(actual) >= halation_scenes.luma(previous)).all())
                previous = actual
                if not s:
                    np.testing.assert_array_equal(actual, packed)
                if color == 1:
                    np.testing.assert_array_equal(actual[:, :, 2:], packed[:, :, 2:])
                for y in (0, 16, 255):
                    flat = packed.copy(); flat[:, :, :2] = y
                    np.testing.assert_array_equal(e.run(flat, config)[0], flat)

    def test_reductions_partial_cells_padding_and_split(self):
        for r in (4, 8, 12, 16, 20, 32, 64):
            for tint in (0, 1, 2):
                config = oracle.Config(gain=512, threshold=200, reduction=r, tint=tint, floor=0)
                packed = target(130, 97)
                full, t = self.engine.run(packed, config, padding=12)
                split, _ = self.engine.run(packed, config, padding=12, split=(1, 1))
                expected, _ = oracle.process(packed, config, t, (t['add'], t['tint']))
                np.testing.assert_array_equal(full, expected)
                np.testing.assert_array_equal(split, expected)

    def test_tables_have_unit_steps_and_dither_is_bounded(self):
        # Exhaust every base luma and glow code, including rounding midpoints,
        # tile joins, clamped edges, full white and the 254 -> 255 endpoint.
        for r in (4, 8, 12, 16, 20, 32, 64):
            config = oracle.Config(gain=256, reduction=r, tint=0)
            t = self.engine.prepare(config)
            output = np.arange(256)[:, None]+t['add']
            for axis in (0, 1):
                step = np.diff(output, axis=axis)
                self.assertGreaterEqual(step.min(), 0)
                self.assertLessEqual(step.max(), 1)
            for start in (0, 128):
                width, height = 128*r, 256
                y = np.broadcast_to(np.arange(256, dtype=np.uint8)[:, None], (height, width))
                packed = halation_scenes.pack(y, np.full_like(y, 128), np.full_like(y, 128))
                light = np.tile(np.arange(start, start+128, dtype=np.uint16), ((height+r-1)//r, 1))
                actual, _ = self.engine.run(packed, config, padding=4, light=light, split=(1, 1))
                expected = oracle.composite(packed, light, config, t['add'], t['tint'])
                np.testing.assert_array_equal(actual, expected)
                step = np.diff(halation_scenes.luma(actual), axis=1)
                self.assertGreaterEqual(step.min(), -1)
                self.assertLessEqual(step.max(), 2)
        # C8 reproducer: old quantization jumps 24 -> 26 at h = 10.
        t = self.engine.prepare(config)
        np.testing.assert_array_equal(20+t['add'][20, 8:12], [24, 25, 26, 26])
        old = 20+t['add'][20, np.arange(256) & ~1]
        self.assertEqual(np.diff(old).max(), 2)

    def test_glow_has_no_cell_grid_steps(self):
        """A light that rises evenly across the cells reads as an even ramp, along rows and down columns: no
        plateau at a cell center and no step at a cell edge (the stair-steps users saw around STRONG and
        ULTRA lamps when cell light was interpolated with smoothstep weights: slope 0.33x to 1.5x the mean)."""
        for r in (16, 12, 8):
            config = oracle.Config(gain=256, reduction=r, tint=0)
            cells, length = 24, 4
            for vertical in (False, True):
                ramp = (np.arange(cells)*8).astype(np.uint16)
                light = np.tile(ramp[:, None], (1, length)) if vertical else np.tile(ramp, (length, 1))
                height, width = light.shape[0]*r, light.shape[1]*r
                y = np.zeros((height, width), np.uint8)
                packed = halation_scenes.pack(y, y+128, y+128)
                actual, t = self.engine.run(packed, config, light=light)
                np.testing.assert_array_equal(actual, oracle.composite(packed, light, config, t['add'], t['tint']))
                added = halation_scenes.luma(actual).astype(float)                # base 0: luma added = light code
                profile = added.mean(1) if vertical else added.mean(0)
                lo, hi = 3*r, 20*r                                     # away from the clamped ends
                slope = (profile[lo+4:hi+4]-profile[lo:hi])/4
                mean = 8/r
                self.assertAlmostEqual(slope.mean(), mean, delta=0.02*mean, msg=(r, vertical))
                self.assertGreater(slope.min(), 0.85*mean, (r, vertical))
                self.assertLess(slope.max(), 1.15*mean, (r, vertical))

    def test_x4_shape_selectivity_cap_and_noise(self):
        self.measurements = acceptance.measure(self.engine.run)

    def test_noisy_lamp_is_bit_exact(self):
        packed = halation_scenes.dark_lamp(720, 480)
        for color in range(3):
            config = self.engine.setting(4, color, oracle.LARGE, 720)
            actual, t = self.engine.run(packed, config, padding=16, split=(23, 45))
            expected, _ = oracle.process(packed, config, t, (t['add'], t['tint']))
            np.testing.assert_array_equal(actual, expected)
            self.assertTrue((halation_scenes.luma(actual) > halation_scenes.luma(packed)).any())

    def test_size_is_bit_exact_shrinks_the_glow_and_keeps_the_sources(self):
        """SIZE (config.spread): bit-exact with the oracle at every size, alone and with a teleconverter's
        scale; REALISTIC < MEDIUM < LARGE in glow width; the light sources (the weighted source plane) do
        not change."""
        packed = halation_scenes.dark_lamp(720, 480)
        widths, sources = {}, {}
        for size in range(3):
            config = self.engine.setting(4, 0, size, 720)
            for scale in (0, 191):
                c = dataclasses.replace(config, scale=scale)
                actual, t = self.engine.run(packed, c, padding=16, split=(7, 9))
                expected, debug = oracle.process(packed, c, t, (t['add'], t['tint']))
                np.testing.assert_array_equal(actual, expected, (size, scale))
                if scale == 0:
                    widths[size] = glow_width(actual, packed)
                    sources[size] = debug['q']
        self.assertGreater(widths[2], widths[1])
        self.assertGreater(widths[1], widths[0])
        np.testing.assert_array_equal(sources[0], sources[2])

    def test_spread_scale_is_bit_exact_and_shrinks_the_glow(self):
        """A teleconverter's spread scale (Q8): fractional box spreads, ring and surround rounded, bit-exact
        with the oracle; 256 and 0 are the unscaled engine; a smaller scale gives a narrower glow."""
        packed = halation_scenes.dark_lamp(720, 480)
        base = self.engine.setting(4, 0, oracle.LARGE, 720)
        unscaled, _ = self.engine.run(packed, base, padding=16)
        widths = {}
        for scale in (256, 205, 143, 64):
            config = dataclasses.replace(base, scale=scale)
            actual, t = self.engine.run(packed, config, padding=16, split=(7, 9))
            expected, _ = oracle.process(packed, config, t, (t['add'], t['tint']))
            np.testing.assert_array_equal(actual, expected, scale)
            if scale == 256:
                np.testing.assert_array_equal(actual, unscaled)
            widths[scale] = glow_width(actual, packed)
        self.assertGreater(widths[256], widths[205])
        self.assertGreater(widths[205], widths[143])
        self.assertGreater(widths[143], widths[64])
        # The halation mod's teleconverter cells: 12 px at scale 273 (35 mm), 8 px at 287 (50 mm).
        for reduction, scale in ((12, 273), (8, 287)):
            config = dataclasses.replace(base, reduction=reduction, scale=scale)
            actual, t = self.engine.run(packed, config, padding=16, split=(5, 11))
            expected, _ = oracle.process(packed, config, t, (t['add'], t['tint']))
            np.testing.assert_array_equal(actual, expected, (reduction, scale))
        for bad in (63, 513):
            c = halation_host.Config(*oracle.Config(scale=bad).words())
            self.assertEqual(self.engine.dll.x70_halo_prepare(halation_host.ct.byref(c), halation_host.ct.byref(self.engine.tables)), -22)

    def test_min_code_drops_the_faint_veil_only(self):
        """config.min_code (the X30's look, 5): light codes 1-4 become 0, bit-exact with the oracle; the lamp
        keeps its glow, cells lit at 5 and up keep their light, and the frame's far dark corner stays as
        developed."""
        packed = halation_scenes.dark_lamp(720, 480)
        base = self.engine.setting(4, 0, oracle.LARGE, 720)
        full, _ = self.engine.run(packed, base, padding=16)
        cut = dataclasses.replace(base, min_code=5)
        actual, t = self.engine.run(packed, cut, padding=16, split=(7, 9))
        expected, _ = oracle.process(packed, cut, t, (t['add'], t['tint']))
        np.testing.assert_array_equal(actual, expected)
        glow = halation_scenes.luma(actual).astype(int)-halation_scenes.luma(packed)
        self.assertGreater(glow.max(), 10, 'the lamp still glows')
        self.assertLessEqual(int((halation_scenes.luma(actual) != halation_scenes.luma(packed)).sum()),
                             int((halation_scenes.luma(full) != halation_scenes.luma(packed)).sum()),
                             'no more pixels changed than before')
        np.testing.assert_array_equal(actual[-8:, -8:], packed[-8:, -8:])

    def test_half_resolution_is_bit_exact_with_one_light_per_block(self):
        """config.half (FM_HALATION_HALF, the X30's HALATION SPEED FAST with min_code 5): bit-exact with the
        oracle for every color, strength and size, whole and split; in each 2 x 2 block every pixel of one Y
        gains the same; on a dark gradient beside a lamp the glow's profile at block resolution steps at
        most 1 level in its gentle tail (<= 8 levels) and there matches the full-resolution glow within 1."""
        e = self.engine
        packed = halation_scenes.dark_lamp(720, 480)
        for color in range(3):
            for s, size in ((1, 0), (4, oracle.LARGE), (3, 1)):
                config = dataclasses.replace(e.setting(s, color, size, 720), min_code=5, half=1)
                actual, t = e.run(packed, config, padding=16, split=(9, 13))
                expected, _ = oracle.process(packed, config, t, (t['add'], t['tint']))
                np.testing.assert_array_equal(actual, expected, (color, s, size))
        rough = target(130, 97)
        config = dataclasses.replace(e.setting(4, 2, oracle.LARGE, 130), reduction=12, scale=273, half=1)
        actual, t = e.run(rough, config, padding=12, split=(3, 5))
        np.testing.assert_array_equal(actual, oracle.process(rough, config, t, (t['add'], t['tint']))[0])
        width, height = 1440, 960
        y = np.broadcast_to(np.linspace(6, 40, width).round().astype(np.uint8), (height, width)).copy()
        yy, xx = np.mgrid[:height, :width]
        y[np.hypot(xx-500, yy-480) <= 50] = 255
        flat = np.full_like(y, 128)
        gradient = halation_scenes.pack(y, flat, flat)
        full_config = dataclasses.replace(e.setting(4, 0, oracle.LARGE, width), min_code=5)
        half_config = dataclasses.replace(full_config, half=1)
        half, t = e.run(gradient, half_config, padding=8, split=(17, 29))
        expected, _ = oracle.process(gradient, half_config, t, (t['add'], t['tint']))
        np.testing.assert_array_equal(half, expected)
        full, _ = e.run(gradient, full_config, padding=8)
        glow = halation_scenes.luma(half).astype(int)-y
        blocks = glow.reshape(height//2, 2, width//2, 2)
        same = y.reshape(height//2, 2, width//2, 2) == y.reshape(height//2, 2, width//2, 2)[:, :1, :, :1]
        np.testing.assert_array_equal(np.where(same, blocks, 0), np.where(same, blocks[:, :1, :, :1], 0))
        self.assertGreater(glow.max(), 10, 'the lamp glows')
        band = slice(480-128, 480+128)
        profile = {}
        for name, plane in (('half', half), ('full', full)):
            g = (halation_scenes.luma(plane).astype(float)-y)[band]
            profile[name] = g.reshape(g.shape[0], width//2, 2).mean(axis=(0, 2))
        for side in (slice((500+50+10)//2, None), slice((500-50-10)//2-1, None, -1)):
            tail = profile['half'][side] <= 8
            steps = np.abs(np.diff(profile['half'][side]))[tail[1:] & tail[:-1]]
            self.assertGreater(steps.size, 30)
            self.assertLessEqual(float(steps.max()), 1.0)
            self.assertLessEqual(float(np.abs(profile['half'][side]-profile['full'][side])[tail].max()), 1.0)

    def test_half_zero_is_the_full_resolution_path(self):
        """half 0 composites every pixel: the same bytes as before the X30's option existed (oracle)."""
        packed = halation_scenes.dark_lamp(720, 480)
        config = self.engine.setting(4, 1, oracle.LARGE, 720)
        self.assertEqual(config.half, 0)
        actual, t = self.engine.run(packed, config, padding=16, split=(7, 9))
        np.testing.assert_array_equal(actual, oracle.process(packed, config, t, (t['add'], t['tint']))[0])

    def test_a_frame_without_excess_stops_at_the_pooled_source(self):
        """The X30 mask's early-out: no luma above the threshold (244) gives no lit cell and an all-zero light
        plane, whatever planes 2 and 3 held, and compositing changes nothing."""
        rng = np.random.default_rng(11)
        y = rng.integers(0, 244, (97, 130), dtype=np.uint8)
        chroma = rng.integers(0, 256, (97, 130), dtype=np.uint8)
        packed = halation_scenes.pack(y, chroma, 255-chroma)
        for r, half in ((4, 0), (8, 1), (12, 1), (16, 0), (32, 1)):
            config = dataclasses.replace(self.engine.setting(4, 0, oracle.LARGE, 130), reduction=r, half=half,
                                         min_code=5*half)
            light, lit = self.engine.mask(packed, config, scratch=0xbeef)
            self.assertEqual(lit, 0)
            self.assertFalse(light.any())
            np.testing.assert_array_equal(self.engine.run(packed, config)[0], packed)

    def test_clipped_light_without_a_dark_surround_has_no_source(self):
        """Excess everywhere and no dark surround (a clipped frame, a bright wall): the weighted source is 0, so
        the X30 mask stops before the spreads: no lit cell, the oracle's light (none)."""
        wall = np.where(np.arange(90) < 45, 255, 200).astype(np.uint8)[None, :].repeat(60, 0)
        for y in (np.full((60, 90), 255, np.uint8), wall):
            packed = halation_scenes.pack(y, np.full_like(y, 128), np.full_like(y, 128))
            config = self.engine.setting(4, 0, oracle.LARGE, 90)
            light, lit = self.engine.mask(packed, config, scratch=0x7777)
            t = self.engine.prepare(config)
            expected, debug = oracle.mask(y, config, t, packed[:, :, 2:])
            self.assertTrue((debug['e16'] > 0).any(), 'there is excess')
            np.testing.assert_array_equal(light, expected)
            self.assertEqual(lit, 0)

    def test_the_bounded_mask_gives_the_whole_frames_light(self):
        """The X30 mask works only on the box of cells with excess grown by the surround's reach, then on the
        weighted source's box grown by the spreads' reach: its light equals the oracle's and every other body's
        mask's for lights in the middle, at the edges and corners, far apart and filling the frame, at 4-16
        pixel cells, rings 1-8, spread scales, sizes and min_code 5, whatever planes 2 and 3 held before."""
        configs = []
        for r, ring, scale, size, min_code in ((4, 8, 0, 2, 0), (4, 1, 287, 0, 5), (8, 3, 0, 1, 0),
                                               (8, 8, 191, 2, 5), (12, 3, 273, 2, 0), (16, 8, 0, 2, 5),
                                               (16, 1, 64, 0, 0), (4, 3, 512, 2, 0)):
            base = self.engine.setting(4, (r // 4) % 3, size, 640)
            configs.append(dataclasses.replace(base, reduction=r, ring=ring, scale=scale, min_code=min_code))
        checked = 0
        for width, height in ((130, 97), (200, 150), (64, 40), (34, 18)):
            for name, spots in placements(width, height).items():
                packed = lights(width, height, spots)
                y = packed[:, :, :2].reshape(height, -1)
                for config in configs:
                    light, lit = self.engine.mask(packed, config, scratch=0xa5a5)
                    t = self.engine.prepare(config)
                    expected, _ = oracle.mask(y, config, t, packed[:, :, 2:])
                    np.testing.assert_array_equal(light, expected, (width, height, name, config))
                    self.assertEqual(lit, int(np.count_nonzero(expected & 255)))
                    np.testing.assert_array_equal(self.plain.mask(packed, config)[0], light)
                    checked += lit > 0
        self.assertGreater(checked, 150, 'most cases have light')

    def test_the_x30_build_gives_every_other_bodys_bytes(self):
        """FM_HALATION_HALF 1 (the X30's bounded mask and compositing) and 0 (every other body's) give the same
        light and pixels for half 0, on the selectivity card at full size and the noisy lamp, whole and split."""
        card = halation_scenes.card()
        for color in range(3):
            config = self.engine.setting(4, color, oracle.LARGE, 4896)
            light, lit = self.engine.mask(card, config)
            expected, plain_lit = self.plain.mask(card, config)
            np.testing.assert_array_equal(light, expected)
            self.assertEqual(lit, plain_lit)
            self.assertGreater(lit, 0)
        lamp = halation_scenes.dark_lamp(720, 480)
        for color, size, min_code in ((0, 2, 0), (1, 0, 5), (2, 1, 0)):
            config = dataclasses.replace(self.engine.setting(4, color, size, 720), min_code=min_code)
            for split in (None, (7, 9)):
                np.testing.assert_array_equal(self.engine.run(lamp, config, padding=16, split=split)[0],
                                              self.plain.run(lamp, config, padding=16, split=split)[0])

    def test_compositing_by_row_bands_in_the_lit_rectangle_gives_the_whole_bytes(self):
        """The X30's two-core compositing: x70_halo_composite_rows over lit_bounds' rectangle in row bands (odd
        ones too: FAST's first odd row takes its block's light from the row above), in place or in copies of the
        rectangle's rows, with each lane's kept walks however the bands are ordered and shared between two
        lanes, gives x70_halo_composite's bytes, half and full resolution, at 16-, 12- and 8-pixel cells;
        nothing outside the rectangle changes."""
        def meet(n):           # core 1 from the top, CPU0 from the bottom up, then stealing downward
            top = n // 2
            return [(k, 1) for k in range(top)] + [(k, 0) for k in range(n-1, top-1, -1)]
        def interleave(n):     # each band on the other lane than the one before
            return [(k, k & 1) for k in range(n)]
        cases = 0
        for (width, height), spots in (((640, 360), [(200, 120, 9), (500, 300, 3)]),
                                       ((642, 362), [(2, 2, 4), (638, 358, 3)]),
                                       ((408, 250), [(204, 125, 40)])):
            packed = lights(width, height, spots)
            for reduction, scale, half in ((16, 0, 1), (12, 273, 1), (8, 287, 0), (16, 0, 0)):
                config = dataclasses.replace(self.engine.setting(4, reduction % 3, oracle.LARGE, width),
                                             reduction=reduction, scale=scale, half=half, min_code=5*half)
                whole, _ = self.engine.run(packed, config, padding=12)
                t = self.engine.prepare(config)
                np.testing.assert_array_equal(whole, oracle.process(packed, config, t, (t['add'], t['tint']))[0])
                for band_rows, copy, lanes in ((reduction // 2, False, None), (reduction // 2, True, meet),
                                               (reduction, False, interleave), (2, True, meet),
                                               (6, False, interleave), (5, True, meet)):
                    got, bounds, pieces = self.engine.bands(packed, config, band_rows, padding=12, copy=copy,
                                                            lanes=lanes)
                    np.testing.assert_array_equal(got, whole, (width, reduction, half, band_rows, copy))
                    x0, y0, x1, y1 = bounds
                    self.assertTrue(x0 % 2 == y0 % 2 == x1 % 2 == 0 and x1 <= width and y1 <= height)
                    changed = np.argwhere((whole != packed).any(axis=2))
                    self.assertTrue((changed[:, 0] >= y0).all() and (changed[:, 0] < y1).all())
                    self.assertTrue((changed[:, 1]*2 >= x0).all() and (changed[:, 1]*2 < x1).all())
                    self.assertGreater(pieces, 0)
                    cases += 1
        self.assertEqual(cases, 72)

    def test_draft_keeps_the_full_planes_lights(self):
        """The RAW editor's preview is a 2:1 downscale of the developed plane. Averaging before the threshold
        loses a small light under the draft's 244 threshold; the source's own extraction keeps it, and mapping
        those cell planes onto the draft's grid lights the draft."""
        width, height = 1536, 1024
        y = np.full((height, width), 16, np.uint8)
        y[40:42, 300] = 255
        chroma = np.full((height, width), 128, np.uint8)
        source = halation_scenes.pack(y, chroma, chroma)
        low = y.reshape(height//2, 2, width//2, 2).mean((1, 3)).round().astype(np.uint8)
        flat = np.full_like(low, 128)
        draft = halation_scenes.pack(low, flat, flat)
        self.assertLess(int(halation_scenes.luma(draft).max()), 244, 'the downscaled light is under the threshold')
        target = dataclasses.replace(self.engine.setting(4, 0, oracle.LARGE, width//2), reduction=4, scale=161)
        light, lit = self.engine.mask(draft, target)
        self.assertEqual(lit, 0, 'the draft loses the light')
        full = dataclasses.replace(self.engine.setting(4, 0, oracle.LARGE, width), reduction=8, scale=161)
        mapped, mapped_lit = self.engine.mapped_mask(source, full, target, width//2, height//2)
        self.assertGreater(mapped_lit, 0, 'the full-plane planes mapped to the draft cells keep the light')
        self.assertTrue(mapped.any())

    def test_map_cells_is_the_area_weighted_cell_average(self):
        """x70_halo_map_cells: each target cell's excess and linear entries are the area-weighted mean of the
        source cells over the same picture rectangle, rounded to nearest, including partial last cells and a
        target raster that is not a whole number of cells."""
        rng = np.random.default_rng(77)
        for width, height, cell, tw, th, tcell in ((130, 97, 12, 64, 40, 4), (1536, 1024, 8, 768, 512, 4),
                                                  (90, 60, 8, 50, 40, 4)):
            cols, rows = (width + cell - 1)//cell, (height + cell - 1)//cell
            tcols, trows = (tw + tcell - 1)//tcell, (th + tcell - 1)//tcell
            ex = rng.integers(0, 65536, (rows, cols), dtype=np.uint16)
            li = rng.integers(0, 65536, (rows, cols), dtype=np.uint16)
            got_e, got_l = self.engine.map_cells(ex, li, cell, width, height, tcell, tw, th)

            def bounds(count, target_cell, target, source):
                return [min((min(i*target_cell, target)*source + target - 1)//target, source)
                        for i in range(count + 1)]
            xb = bounds(tcols, tcell, tw, width)
            yb = bounds(trows, tcell, th, height)
            for ty in range(trows):
                y0, y1 = yb[ty], yb[ty + 1]
                for tx in range(tcols):
                    x0, x1 = xb[tx], xb[tx + 1]
                    se = sl = tot = 0
                    for fy in range(rows):
                        sy0, sy1 = fy*cell, min((fy + 1)*cell, height)
                        oy = min(y1, sy1) - max(y0, sy0)
                        if oy <= 0:
                            continue
                        for fx in range(cols):
                            sx0, sx1 = fx*cell, min((fx + 1)*cell, width)
                            ox = min(x1, sx1) - max(x0, sx0)
                            if ox <= 0:
                                continue
                            w = ox*oy
                            tot += w
                            se += w*int(ex[fy, fx])
                            sl += w*int(li[fy, fx])
                    self.assertEqual(got_e[ty, tx], (se + tot//2)//tot, (width, height, cell, tw, th, ty, tx))
                    self.assertEqual(got_l[ty, tx], (sl + tot//2)//tot, (width, height, cell, tw, th, ty, tx))

    def test_measure_draft_puts_the_mapped_planes_in_the_workspace(self):
        """x70_halo_measure_draft extracts the full plane at its own cell size and leaves the mapped target
        cell planes in workspace planes 0 and 1, with the tables reduction restored; the mask then lights
        the lamp the draft's own downscale loses."""
        width, height, target_width, target_height = 1536, 1024, 768, 512
        y = np.full((height, width), 16, np.uint8)
        y[40:42, 300] = 255
        chroma = np.full((height, width), 128, np.uint8)
        source = np.ascontiguousarray(halation_scenes.pack(y, chroma, chroma))
        target = dataclasses.replace(self.engine.setting(4, 0, oracle.LARGE, target_width), reduction=4, scale=161)
        self.engine.prepare(target)
        cols, rows = target_width//4, target_height//4
        cells = cols*rows
        planes = [(halation_host.U16*cells)() for _ in range(4)]
        columns = (halation_host.U32*cols)()
        workspace = halation_host.Workspace((ct.POINTER(halation_host.U16)*4)(*planes), cells, columns, cols)
        accumulators = (halation_host.U32*(2*cols))()
        status = self.engine.dll.x70_halo_measure_draft(
            source.ctypes.data_as(ct.POINTER(halation_host.U8)), width, height, width*2,
            ct.byref(self.engine.tables), ct.byref(workspace), accumulators, 8, target_width, target_height)
        self.assertEqual(status, 0)
        self.assertEqual(self.engine.tables.config.reduction, 4)
        # Planes 0 and 1 equal the full-plane extraction mapped onto the target grid.
        full = dataclasses.replace(self.engine.setting(4, 0, oracle.LARGE, width), reduction=8, scale=161)
        excess, linear = self.engine.extraction(source, full)
        d_e, d_l = self.engine.map_cells(excess, linear, 8, width, height, 4, target_width, target_height)
        np.testing.assert_array_equal(np.ctypeslib.as_array(planes[0]),
                                      np.ascontiguousarray(d_e, dtype=np.uint16).reshape(-1))
        np.testing.assert_array_equal(np.ctypeslib.as_array(planes[1]),
                                      np.ascontiguousarray(d_l, dtype=np.uint16).reshape(-1))
        raw = np.zeros(height*target_width*2 + 64, np.uint8)
        target_raster = halation_host.Raster(raw.ctypes.data_as(ct.POINTER(halation_host.U8)),
                                             target_width, target_height, target_width*2)
        lit = self.engine.dll.x70_halo_mask(ct.byref(target_raster), ct.byref(self.engine.tables),
                                             ct.byref(workspace))
        self.assertGreater(lit, 0)
        self.assertTrue(np.ctypeslib.as_array(planes[2]).any())

    def test_no_lit_cell_has_no_bounds(self):
        """lit_bounds returns 0 (no rectangle) when no cell is lit: compositing is skipped."""
        y = np.full((97, 130), 30, np.uint8)
        packed = halation_scenes.pack(y, y+98, y+98)
        got, bounds, pieces = self.engine.bands(packed, self.engine.setting(4, 0, oracle.LARGE, 130), 8)
        self.assertIsNone(bounds)
        np.testing.assert_array_equal(got, packed)


if __name__ == '__main__':
    unittest.main()
