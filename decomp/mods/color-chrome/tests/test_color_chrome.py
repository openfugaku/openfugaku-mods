"""Run the linked color-chrome mod on the Rust CPU against synthetic requests.

The stock boundaries (metadata_start_compression, metadata_begin_compression,
the core-1 worker-slot poll) are stubbed at their own addresses; the pass
and lib/still-passes are the real code. The tests check which encode gets
the pass, that it runs before grain's slot, that OFF leaves the plane
byte-identical, that a CPU0 pass over a whole 4896 x 3264 plane equals
lib/color-chrome's law.py, the statuses and the settings section. The core-1
handoff runs on a booted board in the walkthroughs; REALA ACE needs lib/films
and is covered there too.
"""
from pathlib import Path
import struct
import unittest

import numpy as np
from elftools.elf.elffile import ELFFile

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest  # noqa: E402
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture  # noqa: E402
from decomp.mods.lib.color_chrome import law  # noqa: E402

WIDTH, HEIGHT, PITCH = 4896, 3264, 9888
PLANE = 0x46aa47c0
CACHED_PLANE = PLANE & ~(1 << 30)
CONTINUOUS_DRIVE = 1
CPU0_ALONE = 3
NO_SLOT = 0xffffffce
# struct image_work (media/image_work.h) and the record stage mode of a RAW CONVERSION.
IMAGE_PRIMARY, IMAGE_VENDOR, CONVERSION_STAGE = 0x54, 0x91c, 9
UI_MODE, SHOOTING, PLAYBACK = 0xcbd3e0, 3, 1   # X70 current UI mode byte (lib/resources/native-state)


def plane_pixels(seed=7):
    """Packed rows: a third neutral, the rest random colors, padded to PITCH."""
    rng = np.random.default_rng(seed)
    packed = rng.integers(0, 256, (HEIGHT, WIDTH // 2, 4), dtype=np.uint8)
    packed[: HEIGHT // 3, :, 2:] = 128
    raster = np.full((HEIGHT, PITCH), 0x5a, np.uint8)
    raster[:, :WIDTH * 2] = packed.reshape(HEIGHT, WIDTH * 2)
    return raster


class ColorChromeFixture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('color-chrome')
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})
        cls.raster = plane_pixels()

    def setUp(self):
        self.f = NativeFixture(self.build, extra_sections=('overlay4a',))
        s, h = self.symbols, self.f.h
        self.s = s
        self.calls = []
        h.stub(s['metadata_begin_compression'], lambda c: self.calls.append('stock') or 0,
               label='Stock begin handler: runs once per entry')
        h.stub(s['metadata_start_compression'], 0, label='Stock compression start')
        h.stub(s['dispatch_poll_reserved_wait'], NO_SLOT,
               label='Core-1 worker slot semaphore poll: none free (-50), so CPU0 runs every row')
        self.request = h.alloc(0x148)
        state, self.event = h.alloc(0x30), h.alloc(0x20)
        self.f.put(state + 0x28, self.request)
        self.f.put(self.event + 0x1c, state)
        self.set_drive(0)
        h.write(UI_MODE, bytes([SHOOTING]))

    def set_drive(self, mode):
        self.f.put(self.s['ui_input_settings'] + 0x10, mode)

    def decode(self, text):
        data = text.encode()
        address = self.f.h.alloc(len(data) + 1, data=data + b'\0')
        return self.f.call(self.s['chrome_decode'], (address, len(data)), max_instructions=40_000_000)

    def encode(self):
        out = self.f.h.alloc(64)
        writer = self.f.h.alloc(36, data=struct.pack('<9I', out, 64, 0, 0, 0, 0, 0, 0, 0))
        status = self.f.call(self.s['chrome_encode'], (writer,))
        length = struct.unpack('<I', self.f.h.read(writer + 8, 4))[0]
        return status, self.f.h.read(out, length).decode()

    def request_fields(self, *, kind=1, synchronized=1, plane=PLANE, width=WIDTH, height=HEIGHT, pitch=PITCH,
                       destination=(WIDTH, HEIGHT)):
        """The primary request; the Resize packet's source is the rectangle,
        destination the encoded size (the RAF preview's is 1920 wide)."""
        f, r = self.f, self.request
        f.put(r + 0x0c, kind)
        f.put(r + 0xc0, synchronized)
        f.put(r + 0xa0, destination[0])
        f.put(r + 0xa4, destination[1])
        f.h.write(r + 0xa0 + 0x3c + 8, struct.pack('<6I', 0x1000, 0x1000, plane, pitch // 2, width, height))

    def load_plane(self):
        self.f.h.write(CACHED_PLANE, self.raster.tobytes())

    def read_plane(self):
        return np.frombuffer(self.f.h.read(CACHED_PLANE, HEIGHT * PITCH), np.uint8).reshape(HEIGHT, PITCH)

    def shot(self, arm=True):
        """Start (arms lib/still-passes) and begin the primary request."""
        # A whole-plane pass stores millions of words: no store log here.
        if arm:
            self.f.call(self.s['x70_still_start_stream_primary'], (2, self.request, 0))
        self.calls.clear()
        r = self.f.h.call(self.s['x70_still_begin'], (self.event,), max_instructions=400_000_000,
                          record_stores=False)
        self.assertTrue(r['returned'] and r['failure'] is None, r['failure'])
        self.instructions = r['instructions']
        self.assertEqual(self.calls, ['stock'], 'stock begin runs once, after the passes')

    def word(self, name):
        return self.f.get(self.s[name])

    def expected(self, effect, blue):
        config = law.config(law.load(), effect, blue)
        packed = self.raster[:, :WIDTH * 2].reshape(HEIGHT, WIDTH // 2, 4)
        out = self.raster.copy()
        out[:, :WIDTH * 2] = law.apply(packed, *law.tables(config)).reshape(HEIGHT, WIDTH * 2)
        return out


class ShotTests(ColorChromeFixture):
    def test_off_leaves_the_plane_byte_identical(self):
        self.load_plane()
        self.request_fields()
        self.shot()
        self.assertEqual(self.word('color_chrome_shots'), 0, 'ordinary OFF / OFF never runs the pass')
        self.assertTrue(np.array_equal(self.read_plane(), self.raster))

    def test_a_cpu0_pass_equals_the_law(self):
        self.assertEqual(self.decode('{"effect":"strong","blue":"weak"}'), 1)
        self.load_plane()
        self.request_fields()
        self.shot()
        self.assertEqual((self.word('color_chrome_shots'), self.word('color_chrome_last_status'),
                          self.word('color_chrome_last_rebuilt'), self.word('color_chrome_last_bank')),
                         (1, CPU0_ALONE, 0, 0))
        actual, expected = self.read_plane(), self.expected(2, 1)
        self.assertEqual(int((actual != expected).sum()), 0)
        self.assertFalse(np.array_equal(actual, self.raster), 'the pass changed colored pixels')
        third = HEIGHT // 3
        self.assertTrue(np.array_equal(actual[:third], self.raster[:third]), 'neutral rows unchanged')

    def test_only_an_armed_primary_plane_gets_the_pass(self):
        self.decode('{"effect":"weak"}')
        for fields in (dict(kind=2), dict(synchronized=0), dict(plane=PLANE + 2), dict(width=4897)):
            self.request_fields(**fields)
            self.shot()
            self.assertEqual(self.word('color_chrome_shots'), 0, fields)

    def test_raw_jpeg_second_encode_leaves_the_plane(self):
        """RAW+JPEG begins the same plane twice (RAF preview, then JPEG)."""
        self.f.put(self.s['ui_input_settings'] + 0x6c, 2)      # IMAGE QUALITY RAW+JPEG (ccd_raw 2)
        self.decode('{"effect":"strong"}')
        self.load_plane()
        self.request_fields(destination=(1920, 1280))
        self.shot()
        first = self.read_plane()
        self.assertTrue(np.array_equal(first, self.expected(2, 0)), 'the RAF preview encode applies it')
        self.request_fields()
        self.shot()
        self.assertEqual((self.word('color_chrome_shots'), self.word('color_chrome_last_status')), (1, 6))
        self.assertTrue(np.array_equal(self.read_plane(), first), 'applied once per capture')

    def test_a_crop_window_and_a_16_byte_offset(self):
        """An aspect-ratio crop reads a window of the plane; RAW+JPEG sits 16
        bytes into a cache line. Only the window changes."""
        self.decode('{"effect":"strong"}')
        self.load_plane()
        x0, y0, w, h = 400, 300, 4080, 2400            # bytes from the row start (16 bytes into a line), rows
        self.request_fields(plane=PLANE + y0 * PITCH + x0, width=w, height=h)
        self.shot()
        self.assertEqual(self.word('color_chrome_last_width'), w)
        actual, full = self.read_plane(), self.expected(2, 0)
        window = (slice(y0, y0 + h), slice(x0, x0 + 2 * w))
        self.assertTrue(np.array_equal(actual[window], full[window]), 'the window is processed')
        outside = np.ones(actual.shape, bool)
        outside[window] = False
        self.assertTrue(np.array_equal(actual[outside], self.raster[outside]), 'nothing outside it changes')

    def test_a_begin_without_a_start_never_runs_the_pass(self):
        self.decode('{"effect":"weak"}')
        self.request_fields()
        self.shot()
        self.assertEqual(self.word('color_chrome_shots'), 1)
        self.shot(arm=False)
        self.assertEqual(self.word('color_chrome_shots'), 1, 'a retry of begin consumes no new arm')

    def test_color_runs_before_texture(self):
        self.assertEqual(self.word('x70_still_runs'), 0)
        # FM_StillExr2Entry (fm_still_exr2.h): binding, owner, order.
        entries = range(self.s['__start_fm_still_exr2'], self.s['__stop_fm_still_exr2'], 12)
        orders = [self.f.get(entry + 8) for entry in entries]
        self.assertEqual(orders, sorted(orders))
        self.assertIn(100, orders)

    def test_drive_does_not_skip_a_raw_conversion(self):
        """A RAW CONVERSION's request is unsynchronized and reads its channel
        buffer whole. The conversion properties clear starts it for the
        selected RAF; the metadata of its output claims the request."""
        self.decode('{"blue":"strong"}')
        image = self.f.h.alloc(IMAGE_VENDOR + 0x100)
        self.request = image + IMAGE_PRIMARY
        self.f.put(self.f.get(self.event + 0x1c) + 0x28, self.request)
        self.request_fields(synchronized=0)
        self.f.put(self.request + 0xa8, PLANE)
        self.set_drive(CONTINUOUS_DRIVE)
        self.f.h.write(UI_MODE, bytes([PLAYBACK]))
        self.f.h.stub(self.s['app_fill_bytes'], 0, label='Stock conversion properties clear')
        properties = self.f.h.alloc(4)
        self.f.h.replace_payload(self.s['selected_source'], struct.pack('<2I', 1, 1),    # revision, accepted
                                 reason='a selected RAF with an accepted FM_PictureSource')
        self.f.call(self.s['x70_still_convert_properties_clear'], (properties, 0, 4))
        stage = self.f.h.alloc(0x500)
        self.f.put(stage + 0x78, CONVERSION_STAGE)
        event = self.f.h.alloc(28, data=struct.pack('<7I', stage, 0, 0, 0, image + IMAGE_VENDOR, 0, 0))
        self.f.call(self.s['bind_capture_metadata'], (event,))
        self.shot()
        self.assertEqual((self.word('color_chrome_shots'), self.word('color_chrome_last_status')), (1, CPU0_ALONE))

    def test_a_shot_without_tables_for_its_setting_builds_them(self):
        self.decode('{"effect":"weak"}')
        self.f.h.observe(self.s['x70_still_begin'],
                         lambda c: c.write(self.s['color_chrome_ready'], bytes(4)),
                         label='The tables were built for another setting')
        self.load_plane()
        self.request_fields()
        self.shot()
        self.assertEqual((self.word('color_chrome_last_status'), self.word('color_chrome_last_rebuilt')),
                         (CPU0_ALONE, 1))
        self.assertTrue(np.array_equal(self.read_plane(), self.expected(1, 0)))


class SettingsTests(ColorChromeFixture):
    def test_every_stored_value_loads(self):
        names = ('off', 'weak', 'strong')
        for effect in range(3):
            for blue in range(3):
                parts = [f'"effect":"{names[effect]}"'] * bool(effect) + [f'"blue":"{names[blue]}"'] * bool(blue)
                self.assertEqual(self.decode('{' + ','.join(parts) + '}'), 1)
                self.assertEqual((self.word('color_chrome_effect'), self.word('color_chrome_blue')), (effect, blue))
                self.assertEqual(self.encode(), (0, '{' + ','.join(parts) + '}'), 'defaults are omitted')
                if effect or blue:
                    self.assertEqual(self.word('color_chrome_ready'), effect << 4 | blue << 8 | 1 << 16)

    def test_refusals(self):
        self.decode('{"effect":"strong"}')
        for text in ('{"effect":"Medium"}', '{"effect":"weak","extra":1}', '[]', '{"blue":3}'):
            self.assertEqual(self.decode(text), 0xffffffea, text)
        self.assertEqual(self.word('color_chrome_effect'), 2, 'a refused section changes nothing')

    def test_capitalized_values_are_refused(self):
        self.decode('{"effect":"strong"}')
        for text in ('{"effect":"Strong"}', '{"effect":"Weak"}', '{"blue":"Off"}', '{"blue":"STRONG"}',
                     '{"effect":"weak","blue":"Weak"}'):
            self.assertEqual(self.decode(text), 0xffffffea, text)
        self.assertEqual((self.word('color_chrome_effect'), self.word('color_chrome_blue')), (2, 0),
                         'refused sections change nothing')


if __name__ == '__main__':
    unittest.main()
