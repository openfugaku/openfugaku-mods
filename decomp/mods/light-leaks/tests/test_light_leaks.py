"""Run the linked light-leaks mod on the Rust CPU against synthetic requests.

The stock boundaries (metadata_begin_compression, the compression start
lib/still-passes wraps) and the engine's row stage are stubbed at their own
addresses, and the core-1 worker-slot poll finds no free slot, so
lib/plane-bands hands every row to CPU0 in one call. These tests check the
mod's decisions: which encode gets a leak, the plan drawn per shot, the cache
maintenance around the engine, the statuses and the settings section. The
core-1 split is lib/plane-bands' own tests and the camera's. The engine's pixels are lib/light-leaks'
host tests; shots on a booted board are the walkthroughs.
"""
from pathlib import Path
import struct
import unittest

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture

WIDTH, HEIGHT, PITCH = 4896, 3264, 9888
PLANE = 0x46aa47c0
CACHED_PLANE = PLANE & ~(1 << 30)
SPAN = (HEIGHT - 1) * PITCH + WIDTH * 2
UNIT = 0x1000
APPLIED, EMPTY, REFUSED = 0, 2, 4
NO_SLOT = 0xffffffce


class LeakFixture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('light-leaks')
        cls.symbols = modtest.mod.build.read_symbols('app')
        from elftools.elf.elffile import ELFFile
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})

    def setUp(self):
        self.f = NativeFixture(self.build, extra_sections=('overlay4a',))
        s, h = self.symbols, self.f.h
        self.s = s
        self.applied, self.cache, self.stock, self.plans = [], [], [], []
        h.stub(s['metadata_begin_compression'], lambda c: self.stock.append(1) or 0, label='Stock begin handler')
        h.stub(s['metadata_start_compression'], 0, label='Stock compression start')

        def rows(context):
            plan = struct.unpack('<4I', self.f.h.read(context.arg(0), 4 * 4))
            self.cache.append(('rows', context.arg(2), 0))
            # x70_leak_rows(plan, field, rows, stride, width, first, count)
            self.applied.append(((context.arg(2), context.arg(4), context.arg(6), context.arg(3)), plan,
                                 context.arg(5)))
            return 0
        h.stub(s['x70_leak_rows'], rows, label='Engine row stage: recorded')
        h.stub(s['dispatch_poll_reserved_wait'], NO_SLOT,
               label='Core-1 worker slot semaphore poll: none free (-50), so CPU0 runs every row')
        def maintain(c):
            self.cache.append(({0: 'clean', 1: 'invalidate', 2: 'clean_invalidate'}[c.arg(2)],
                               c.arg(0), c.arg(1)))
            return 1
        h.stub(s['FM_Caches_transfer'], maintain, label='Cache maintenance: recorded')
        if 'FM_Caches_transferEnclosing' in s:
            h.stub(s['FM_Caches_transferEnclosing'], maintain, label='Cache maintenance: recorded')

        h.observe(s['FM_Caches_claim'], lambda c: self.cache.append(('claim', c.arg(0), c.arg(1))),
                  label='Work memory claimed: recorded')
        h.stub(s['FM_Core1Caches_drop'], lambda c: self.cache.append(('drop', 'mod', 0)) or 0,
               label="FujiMod's own memory by line (lib/core1-caches): recorded")
        self.request = h.alloc(0x148)
        state, self.event = h.alloc(0x30), h.alloc(0x20)
        self.f.put(state + 0x28, self.request)
        self.f.put(self.event + 0x1c, state)
        self.f.put(s['ui_input_settings'] + 0x10, 0)
        self.fields()

    def fields(self, width=WIDTH, height=HEIGHT, destination=None):
        f, r = self.f, self.request
        out_width, out_height = destination or (width, height)
        f.put(r + 0x08, 1)
        f.put(r + 0x0c, 1)
        f.put(r + 0xc0, 1)
        f.put(r + 0xa0, out_width)
        f.put(r + 0xa4, out_height)
        f.h.write(r + 0xa0 + 0x3c + 8, struct.pack('<6I', UNIT, UNIT, PLANE, PITCH // 2, width, height))

    def set(self, level, color=0, expired=0):
        text = '{"leaks":"%s","color":"%s","expired":"%s"}' % (
            ('off', 'subtle', 'strong')[level], ('warm', 'red', 'rainbow')[color], ('off', 'on')[expired])
        self.assertEqual(self.decode(text), 1)

    def shot(self):
        self.applied.clear(); self.cache.clear(); self.stock.clear()
        self.f.call(self.s['x70_still_start_stream_primary'], (2, self.request, 0))
        self.f.call(self.s['x70_still_begin'], (self.event,))
        self.assertEqual(self.stock, [1], 'stock begin runs once')

    def get(self, name):
        return self.f.get(self.s['light_leaks_' + name])

    def decode(self, text):
        data = text.encode()
        address = self.f.h.alloc(len(data) + 1, data=data + b'\0')
        return self.f.call(self.s['light_leaks_decode'], (address, len(data)))

    def encode(self):
        out = self.f.h.alloc(96)
        writer = self.f.h.alloc(36, data=struct.pack('<9I', out, 96, 0, 0, 0, 0, 0, 0, 0))
        status = self.f.call(self.s['light_leaks_encode'], (writer,))
        length = struct.unpack('<I', self.f.h.read(writer + 8, 4))[0]
        return status, self.f.h.read(out, length).decode()


class ShotTests(LeakFixture):
    def test_off_skips_the_pass_entirely(self):
        self.shot()
        self.assertEqual(self.applied, [])
        # Only lib/still-passes' maintenance at the shot's start, by line: FujiMod's own memory and the
        # plane. Nothing of the pass's own.
        self.assertEqual(self.cache, [('drop', 'mod', 0), ('clean_invalidate', CACHED_PLANE, HEIGHT * PITCH)])
        self.assertEqual(self.get('shots'), 0)

    def test_a_leak_is_applied_to_the_whole_plane_with_cache_maintenance(self):
        self.set(2)
        for _ in range(30):
            self.shot()
            if self.applied:
                break
        self.assertEqual(len(self.applied), 1)
        # Only the rows the leak changes (x70_leak_span).
        first, count = self.applied[0][2], self.applied[0][0][2]
        start = CACHED_PLANE + first * PITCH
        self.assertEqual(self.applied[0][0], (start, WIDTH, count, PITCH))
        self.assertTrue(0 < count and first + count <= HEIGHT, (first, count))
        # lib/still-passes/exr2/workers retires CPU0's stale lines of the plane by line after the device wrote it and
        # before the row stage reads it (lib/caches: a reader invalidates before it reads), and publishes
        # the leak field to core 1 with FujiMod's own memory (lib/core1-caches). The rows it changes are
        # written back after (CPU0 alone: a clean of only those rows).
        plane = ('clean_invalidate', CACHED_PLANE, HEIGHT * PITCH)
        read = self.cache.index(('rows', start, 0))
        before, after = self.cache[:read], self.cache[read + 1:]
        self.assertIn(plane, before)
        self.assertEqual(before[before.index(plane) - 1], ('drop', 'mod', 0), "FujiMod's own memory, then the plane")
        # lib/plane-bands publishes the leak field with FujiMod's own memory before it offers core 1 rows.
        self.assertEqual(before[-1], ('drop', 'mod', 0))
        self.assertNotIn(start, [op[1] for op in before if op != plane])
        # lib/plane-bands ends its range at the last row's last pixel: the rows may start inside a plane row.
        self.assertEqual([op for op in after if op[1] == start], [('clean', start, (count - 1) * PITCH + WIDTH * 2)])
        # The shot's spare-memory reservation: taken before the plane is read, released after.
        kind, *work = self.cache[-1]
        self.assertEqual(kind, 'clean_invalidate')
        self.assertIn(('claim', *work), before)
        self.assertEqual(self.get('last_status'), APPLIED)
        self.assertGreater(self.get('last_tiles'), 0)
        self.assertGreater(self.get('last_blobs'), 0)

    def test_every_shot_draws_a_different_seed_and_some_frames_have_no_leak(self):
        self.set(1)
        seeds, empty = set(), 0
        for _ in range(60):
            self.shot()
            seeds.add(self.get('last_seed'))
            if self.get('last_status') == EMPTY:
                empty += 1
        self.assertEqual(len(seeds), 60)
        self.assertTrue(0 < empty < 30, empty)

    def test_expired_alone_always_applies(self):
        self.set(0, expired=1)
        for _ in range(10):
            self.shot()
            self.assertEqual(len(self.applied), 1)
            self.assertEqual((self.applied[0][0], self.applied[0][2]), ((CACHED_PLANE, WIDTH, HEIGHT, PITCH), 0))
            self.assertEqual(self.get('last_blobs'), 0)
            self.assertEqual(self.get('last_status'), APPLIED)

    def test_continuous_drive_applies(self):
        self.set(2, expired=1)
        self.f.put(self.s['ui_input_settings'] + 0x10, 1)
        self.shot()
        self.assertEqual(len(self.applied), 1)
        self.assertEqual(self.get('last_status'), APPLIED)

    def test_engine_refusal_is_recorded(self):
        self.set(0, expired=1)
        self.f.h.stub(self.s['x70_leak_field_build'], 0xffffffea, label='Engine refuses the raster')
        self.shot()
        self.assertEqual(self.applied, [])
        self.assertEqual(self.get('last_status'), REFUSED)
        self.assertEqual(self.get('last_tiles'), 0)

    def test_added_aspect_and_scaled_sources(self):
        self.set(0, expired=1)
        for width, height in ((3264, 3264), (3456, 2304), (2496, 1664)):
            self.fields(width, height)
            self.shot()
            self.assertEqual(self.applied[0][0][1:3], (width, height))

    def test_raw_jpeg_second_encode_passes_through(self):
        self.f.put(self.s['ui_input_settings'] + 0x6c, 2)      # IMAGE QUALITY RAW+JPEG (ccd_raw 2)
        self.set(0, expired=1)
        self.fields(destination=(1920, 1280))     # the RAF's preview encode
        self.shot()
        self.assertEqual(len(self.applied), 1)
        self.fields()                                          # the JPEG, from the same plane
        self.shot()
        self.assertEqual(self.applied, [], 'the plane already has the look')


class SettingsTests(LeakFixture):
    def test_roundtrip_and_defaults_omitted(self):
        self.assertEqual(self.encode(), (0, '{}'))
        self.assertEqual(self.decode('{"leaks":"strong","color":"rainbow","expired":"on"}'), 1)
        self.assertEqual((self.get('level'), self.get('color'), self.get('expired')), (2, 2, 1))
        self.assertEqual(self.encode(), (0, '{"leaks":"strong","color":"rainbow","expired":"on"}'))
        self.assertEqual(self.decode('{"leaks":"subtle"}'), 1)
        self.assertEqual((self.get('level'), self.get('color'), self.get('expired')), (1, 0, 0))
        self.assertEqual(self.encode(), (0, '{"leaks":"subtle"}'))
        self.assertEqual(self.decode('{"expired":"on"}'), 1)
        self.assertEqual(self.encode(), (0, '{"expired":"on"}'))

    def test_bad_sections_are_refused_and_change_nothing(self):
        self.set(1, 1, 1)
        for text in ('{"leaks":"Huge"}', '{"color":"Blue"}', '{"expired":"Maybe"}', '{"other":1}', '[]',
                     '{"leaks":"Subtle"}', '{"leaks":"STRONG"}', '{"color":"Warm"}', '{"color":"RAINBOW"}',
                     '{"expired":"On"}', '{"expired":"OFF"}'):
            self.assertEqual(self.decode(text) & 0xffffffff, 0xffffffea, text)
        self.assertEqual((self.get('level'), self.get('color'), self.get('expired')), (1, 1, 1))


if __name__ == '__main__':
    unittest.main()
