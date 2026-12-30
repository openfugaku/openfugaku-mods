"""Run the linked date-stamp mod on the Rust CPU against synthetic requests.

The stock boundaries (metadata_begin_compression, the compression start
lib/still-passes wraps) and the calendar read are stubbed at their own
addresses. The plane is real emulated memory seeded with a pattern; the
pass's output is compared byte for byte with the host renderer's (stamp.c is
the same source), so these tests check the mod's decisions: which encode is
stamped, the clock it reads, the settings section, and where the pixels land.
Shots on a booted board are the walkthroughs.
"""
from pathlib import Path
import importlib.util
import json
import struct
import unittest

import numpy as np
from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.date_stamp.tests import stamp_model as model
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture

WIDTH, HEIGHT = 1632, 1088
PITCH = WIDTH * 2
PLANE = 0x46aa47c0
CACHED_PLANE = PLANE & ~(1 << 30)
UNIT = 0x1000
CONTINUOUS_DRIVE = 1
CLOCK = dict(year=25, month=11, day=6, hour=21, minute=7)
APPLIED, GEOMETRY, CLOCK_INVALID, UNUSABLE, REPEAT = 0, 1, 2, 3, 6


class DateStampFixture(unittest.TestCase):
    mods = ('date-stamp',)

    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(cls.mods[0])
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})

    def setUp(self):
        self.f = NativeFixture(self.build, extra_sections=('overlay4a',))
        s, h = self.symbols, self.f.h
        self.s = s
        self.calls, self.clock_reads, self.cache = [], 0, []
        self.clock = dict(CLOCK)
        h.stub(s['metadata_begin_compression'], lambda c: self.calls.append('stock') or 0,
               label='Stock begin handler')
        h.stub(s['metadata_start_compression'], 0, label='Stock compression start')
        def read_clock(context):
            self.clock_reads += 1
            fields = self.clock
            context.write(context.arg(0), bytes([fields['year'], fields['month'], fields['day'],
                                                  fields['hour'], fields['minute'], 0]))
            return 0
        h.stub(s['calendar_read_wrapper'], read_clock, label='Camera clock')
        def maintain(c):
            self.cache.append(({0: 'clean', 1: 'invalidate', 2: 'clean_invalidate'}[c.arg(2)],
                               c.arg(0), c.arg(1)))
            return 1
        h.stub(s['FM_Caches_transfer'], maintain, label='Cache maintenance: recorded')
        if 'FM_Caches_transferEnclosing' in s:
            h.stub(s['FM_Caches_transferEnclosing'], maintain, label='Cache maintenance: recorded')
        self.request = h.alloc(0x148)
        state, self.event = h.alloc(0x30), h.alloc(0x20)
        self.f.put(state + 0x28, self.request)
        self.f.put(self.event + 0x1c, state)
        self.f.put(s['ui_input_settings'] + 0x10, 0)
        self.seed_plane()
        self.request_fields()

    def seed_plane(self, address=PLANE):
        """A pattern that differs per row and pair, so a stray write shows."""
        rng = np.random.default_rng(11)
        y = rng.integers(20, 200, (HEIGHT, WIDTH), dtype=np.uint8)
        cb = rng.integers(100, 160, (HEIGHT, WIDTH // 2), dtype=np.uint8)
        cr = rng.integers(100, 160, (HEIGHT, WIDTH // 2), dtype=np.uint8)
        self.plane = model.from_ycc(y, cb, cr)
        self.f.h.write(address, self.plane.tobytes())

    def request_fields(self, *, plane=PLANE, width=WIDTH, height=HEIGHT, pitch=PITCH, destination=None, window=None,
                       scale=UNIT):
        f, r = self.f, self.request
        out_width, out_height = destination or (width, height)
        f.put(r + 0x08, 1)
        f.put(r + 0x0c, 1)
        f.put(r + 0xc0, 1)
        f.put(r + 0xa0, out_width)
        f.put(r + 0xa4, out_height)
        f.h.write(r + 0xa0 + 0x3c + 8, struct.pack('<6I', scale, scale, plane, pitch // 2, width, height))
        # The Resize packet's destination (words 14 and 15): native 16:9 and
        # 1:1 encode a centered window of the plane at this size.
        f.h.write(r + 0xa0 + 0x3c + 0x38, struct.pack('<2I', *(window or (0, 0))))

    def decode(self, document):
        data = document.encode()
        address = self.f.h.alloc(len(data) + 1, data=data + b'\0')
        return self.f.call(self.s['date_stamp_decode'], (address, len(data)))

    def encode(self):
        out = self.f.h.alloc(160)
        writer = self.f.h.alloc(36, data=struct.pack('<9I', out, 160, 0, 0, 0, 0, 0, 0, 0))
        status = self.f.call(self.s['date_stamp_encode'], (writer,))
        length = struct.unpack('<I', self.f.h.read(writer + 8, 4))[0]
        return status, self.f.h.read(out, length).decode()

    def shot(self):
        self.calls.clear()
        self.f.call(self.s['x70_still_start_stream_primary'], (2, self.request, 0))
        self.f.call(self.s['x70_still_begin'], (self.event,))
        self.assertEqual(self.calls, ['stock'], 'stock begin runs once, last')

    def current(self):
        return np.frombuffer(self.f.h.read(CACHED_PLANE, HEIGHT * PITCH), np.uint8).reshape(HEIGHT, PITCH).copy()

    def expected(self, fmt='YMD', style='ORANGE LED', corner='RIGHT', clock=None):
        plane = self.plane.copy()
        status, box = model.draw(plane, model.text(fmt, **(clock or CLOCK)), style, corner)
        self.assertEqual(status, 0)
        return plane, box

    def word(self, name):
        return self.f.get(self.s[name])


class ShotTests(DateStampFixture):
    def test_off_changes_nothing_and_reads_nothing(self):
        self.shot()
        np.testing.assert_array_equal(self.current(), self.plane)
        self.assertEqual((self.clock_reads, self.word('date_stamp_shots'), self.cache), (0, 0, []))

    def test_every_option_draws_what_the_renderer_draws(self):
        for fmt, stored_format in zip(model.FORMATS, ('year_month_day', 'day_month_year', 'month_day_year', 'time')):
            for style, stored_style in zip(model.STYLES, ('orange', 'white', 'yellow')):
                for corner in model.CORNERS:
                    with self.subTest(format=fmt, style=style, corner=corner):
                        self.f.h.write(PLANE, self.plane.tobytes())
                        self.assertEqual(self.decode(json.dumps(dict(
                            on='on', style=stored_style, format=stored_format, corner=corner.lower()))), 1)
                        self.shot()
                        want, box = self.expected(fmt, style, corner)
                        np.testing.assert_array_equal(self.current(), want)
                        self.assertEqual(self.word('date_stamp_last_status'), APPLIED)
                        self.assertGreater(np.abs(want.astype(int) - self.plane).sum(), 0)

    def test_the_stamp_is_the_camera_clock(self):
        self.decode('{"on":"on","format":"time"}')
        self.clock.update(hour=3, minute=48)
        self.shot()
        want, _ = self.expected('TIME', clock=dict(CLOCK, hour=3, minute=48))
        np.testing.assert_array_equal(self.current(), want)
        self.assertEqual(self.clock_reads, 1)

    def test_an_invalid_clock_leaves_the_plane(self):
        self.decode('{"on":"on"}')
        self.clock.update(month=0)
        self.shot()
        np.testing.assert_array_equal(self.current(), self.plane)
        self.assertEqual(self.word('date_stamp_last_status'), CLOCK_INVALID)

    def test_a_misaligned_plane_is_left_alone(self):
        self.decode('{"on":"on"}')
        self.request_fields(plane=PLANE + 2)
        # The pass declines before reading the clock; the plane is unchanged.
        self.shot()
        self.assertEqual(self.clock_reads, 0)
        self.assertEqual(self.word('date_stamp_shots'), 0, 'the chain declines a plane it cannot address')

    def test_continuous_drive_is_stamped_too(self):
        self.decode('{"on":"on"}')
        self.f.put(self.s['ui_input_settings'] + 0x10, CONTINUOUS_DRIVE)
        self.shot()
        want, _ = self.expected()
        np.testing.assert_array_equal(self.current(), want)

    def test_raw_jpeg_stamps_once_per_capture(self):
        """The RAF preview (1920 wide) stamps the plane; the JPEG encode of that
        plane is a repeat and leaves it alone."""
        self.f.put(self.s['ui_input_settings'] + 0x6c, 2)      # IMAGE QUALITY RAW+JPEG (ccd_raw 2)
        self.decode('{"on":"on"}')
        self.request_fields(destination=(1920, 1280))
        self.shot()
        once, _ = self.expected()
        np.testing.assert_array_equal(self.current(), once)
        self.request_fields()
        self.shot()
        np.testing.assert_array_equal(self.current(), once, 'not stamped twice')
        self.assertEqual(self.word('date_stamp_last_status'), REPEAT)

    def test_a_cropped_plane_gets_the_stamp_in_its_own_corner(self):
        """An aspect-ratio crop reads a window of the plane: the stamp sits in the window's corner."""
        self.decode('{"on":"on"}')
        height = 612                                   # 8:3 crop of the 1632 wide plane
        top = (HEIGHT - height) // 2
        self.request_fields(plane=PLANE + top * PITCH, height=height)
        self.shot()
        window = self.plane[top:top + height].copy()
        status, _ = model.draw(window, model.text('YMD'))
        self.assertEqual(status, 0)
        want = self.plane.copy()
        want[top:top + height] = window
        np.testing.assert_array_equal(self.current(), want)


    def test_a_native_window_of_the_plane_gets_the_stamp_in_its_own_corner(self):
        """Native 16:9 and 1:1 encode a centered window of the full plane (a
        destination smaller than the source at unit scale): the corner is the window's."""
        self.decode('{"on":"on"}')
        height, width = 612, 1088
        self.request_fields(window=(width, height))
        self.shot()
        top, left = (HEIGHT - height) // 2, (WIDTH - width) // 2
        window = self.plane[top:top + height, left * 2:(left + width) * 2].copy()
        status, _ = model.draw(window, model.text('YMD'))
        self.assertEqual(status, 0)
        want = self.plane.copy()
        want[top:top + height, left * 2:(left + width) * 2] = window
        np.testing.assert_array_equal(self.current()[:, :PITCH], want)


    def test_the_teleconverter_keeps_the_stamp_in_the_saved_corner(self):
        """35 and 50 mm encode a centered window of the plane scaled up to the full size (a Q12 scale
        under 1): the stamp sits in the corner of that window, which is the saved picture's corner."""
        for scale in (3277, 2295):                     # 28/35 and 28/50 of unit
            self.seed_plane()
            self.decode('{"on":"on"}')
            self.request_fields(window=(WIDTH, HEIGHT), scale=scale)
            self.shot()
            # image_warp keeps ((D - 1) * scale/4096 + 1) source pixels, centered (rounded in to even columns).
            span = lambda d: -(-(d - 1) * scale // 4096) + 1
            x, w = (WIDTH - span(WIDTH) + 1) // 2, span(WIDTH)
            left, top, height = (x + 1) & ~1, (HEIGHT - span(HEIGHT) + 1) // 2, span(HEIGHT)
            width = ((x + w) & ~1) - left
            self.assertEqual(self.window(), (left, top, width, height), scale)
            self.assertLess(width, WIDTH * 0.81)
            window = self.plane[top:top + height, left * 2:(left + width) * 2].copy()
            status, _ = model.draw(window, model.text('YMD'))
            self.assertEqual(status, 0)
            want = self.plane.copy()
            want[top:top + height, left * 2:(left + width) * 2] = window
            np.testing.assert_array_equal(self.current()[:, :PITCH], want, scale)

    def window(self):
        return struct.unpack('<4I', self.f.h.read(self.s['x70_still_last_window'], 16))


class SettingsTests(DateStampFixture):
    def test_defaults_are_omitted_and_every_value_round_trips(self):
        self.assertEqual(self.encode(), (0, '{}'))
        document = dict(on='on', style='yellow', format='month_day_year', corner='left')
        self.assertEqual(self.decode(json.dumps(document)), 1)
        self.assertEqual([self.word(n) for n in ('date_stamp_on', 'date_stamp_style', 'date_stamp_format',
                                                  'date_stamp_corner')], [1, 2, 2, 1])
        status, text = self.encode()
        self.assertEqual((status, json.loads(text)), (0, document))
        self.assertEqual(self.decode('{}'), 1)
        self.assertEqual(self.encode(), (0, '{}'))

    def test_unknown_keys_and_values_are_refused(self):
        self.assertEqual(self.decode('{"on":"on"}'), 1)
        for bad in ('{"on":"maybe"}', '{"style":"blue"}', '{"color":"red"}', '{"format":"time","x":1}', '[]'):
            with self.subTest(bad):
                self.assertEqual(self.decode(bad) & 0xffffffff, 0xffffffea)
                self.assertEqual(self.word('date_stamp_on'), 1, 'a refused document changes nothing')

    def test_stored_values_match_exactly_and_capitalized_names_are_refused(self):
        self.assertEqual(self.decode('{"on":"on"}'), 1)
        for bad in ('{"on":"On"}', '{"on":"ON"}', '{"on":"Off"}', '{"style":"Orange"}', '{"style":"ORANGE"}',
                    '{"style":"Yellow"}', '{"format":"YearMonthDay"}', '{"format":"yearmonthday"}',
                    '{"format":"Time"}', '{"corner":"Right"}', '{"corner":"Left"}'):
            with self.subTest(bad):
                self.assertEqual(self.decode(bad) & 0xffffffff, 0xffffffea)
                self.assertEqual([self.word(n) for n in ('date_stamp_on', 'date_stamp_style')], [1, 0],
                                 'a refused document changes nothing')



NEGATIVE_LIB = DIRECTORY.parent/'lib/film-negative'
NO_SLOT = 0xffffffce


def film_negative_model():
    spec = importlib.util.spec_from_file_location('film_negative_model', NEGATIVE_LIB/'model.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


@unittest.skipUnless((NEGATIVE_LIB/'model.py').exists(), 'FILM BORDERS > NEGATIVE is not in this checkout')
class NegativeChain(DateStampFixture):
    """With FILM BORDERS > NEGATIVE the border pass negates the plane first;
    the stamp is then drawn in the negative's colors, so it inverts back to
    its style with the picture. The whole chain runs on the Rust CPU (core 1's
    slot poll stubbed: CPU0 negates every row)."""
    mods = ('date-stamp', 'film-borders')

    def setUp(self):
        super().setUp()
        self.f.h.stub(self.s['dispatch_poll_reserved_wait'], NO_SLOT,
                      label='Core-1 worker slot semaphore poll: none free (-50), so CPU0 runs every row')
        self.negative = film_negative_model()

    def shot(self):
        self.calls.clear()
        self.f.call(self.s['x70_still_start_stream_primary'], (2, self.request, 0))
        r = self.f.h.call(self.s['x70_still_begin'], (self.event,), max_instructions=400_000_000,
                          record_stores=False)
        self.assertTrue(r['returned'] and r['failure'] is None, r['failure'])
        self.assertEqual(self.calls, ['stock'], 'stock begin runs once, last')

    def negated(self):
        packed = self.plane.reshape(HEIGHT, WIDTH // 2, 4)
        return self.negative.negate_packed(packed).reshape(HEIGHT, PITCH).copy()

    def test_the_stamp_on_a_negative_is_exposed_in_negative_colors(self):
        for style, stored in zip(model.STYLES, ('orange', 'white', 'yellow')):
            with self.subTest(style=style):
                self.f.h.write(PLANE, self.plane.tobytes())
                self.assertEqual(self.decode(json.dumps(dict(on='on', style=stored))), 1)
                data = b'{"negative":"on"}'
                self.assertEqual(self.f.call(self.s['negative_decode'],
                                             (self.f.h.alloc(len(data) + 1, data=data + b'\0'), len(data))), 1)
                self.shot()
                self.assertEqual(self.word('negative_last_status'), 0)
                want = self.negated()
                status, _ = model.draw(want, model.text('YMD', **CLOCK), style, negative=True)
                self.assertEqual(status, 0)
                np.testing.assert_array_equal(self.current(), want)
                self.assertEqual(self.word('date_stamp_last_status'), APPLIED)

    def test_without_negative_the_stamp_keeps_its_colors(self):
        self.decode('{"on":"on"}')
        self.shot()
        want, _ = self.expected()
        np.testing.assert_array_equal(self.current(), want)


if __name__ == '__main__':
    unittest.main()
