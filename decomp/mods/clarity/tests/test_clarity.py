"""Run the linked clarity mod on the Rust CPU against synthetic requests.

The stock boundaries (metadata_start_compression, metadata_begin_compression,
the core-1 worker-slot poll) are stubbed at their own addresses; the pass
and lib/still-passes are the real code. The tests check which encode gets
the pass, that it runs between Color Chrome's and grain's slots, that zero
leaves the plane byte-identical, that a CPU0 pass over a whole 4896 x 3264
plane equals lib/clarity's reference for every strength, the statuses and the
settings section. The core-1 handoff runs on a booted board in the
walkthroughs.
"""
from pathlib import Path
import struct
import unittest

import numpy as np
from elftools.elf.elffile import ELFFile

from decomp.mods.lib.tests import build_mode

# The native integration cases share a prepared X70 runtime image. Apply
# the frozen legacy file gate before collecting the individual cases.
build_mode.skip_or_fail(file=__file__)

DIRECTORY = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest  # noqa: E402
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture  # noqa: E402
from decomp.mods.lib.clarity.tests import clarity_oracle as oracle  # noqa: E402
from decomp.mods.lib.clarity.tests import clarity_scenes as scenes  # noqa: E402

WIDTH, HEIGHT, PITCH = 4896, 3264, 9888
PLANE = 0x46aa47c0
CACHED_PLANE = PLANE & ~(1 << 30)
CPU0_ALONE, REPEAT = 3, 6
UI_MODE, SHOOTING = 0xcbd3e0, 3   # X70 current UI mode byte (lib/resources/native-state)
NO_SLOT = 0xffffffce


def section(value):
    return '{"value":%d}' % value


class ClarityFixture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('clarity')
        cls.symbols = modtest.mod.build.read_symbols('app')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols.update({s.name: s['st_value'] for s in
                                ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})
        packed = scenes.blobs(WIDTH, HEIGHT)
        cls.packed = packed
        cls.raster = np.full((HEIGHT, PITCH), 0x5a, np.uint8)
        cls.raster[:, :WIDTH*2] = packed.reshape(HEIGHT, WIDTH*2)

    def setUp(self):
        self.f = NativeFixture(self.build, extra_sections=('overlay4a', 'overlay4b'))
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
        self.f.put(s['ui_input_settings'] + 0x10, 0)
        h.write(UI_MODE, bytes([SHOOTING]))

    def decode(self, text):
        data = text.encode()
        address = self.f.h.alloc(len(data) + 1, data=data + b'\0')
        return self.f.call(self.s['clarity_decode'], (address, len(data)), max_instructions=40_000_000)

    def encode(self):
        out = self.f.h.alloc(64)
        writer = self.f.h.alloc(36, data=struct.pack('<9I', out, 64, 0, 0, 0, 0, 0, 0, 0))
        status = self.f.call(self.s['clarity_encode'], (writer,))
        length = struct.unpack('<I', self.f.h.read(writer + 8, 4))[0]
        return status, self.f.h.read(out, length).decode()

    def request_fields(self, *, kind=1, synchronized=1, plane=PLANE, width=WIDTH, height=HEIGHT, pitch=PITCH,
                       destination=(WIDTH, HEIGHT)):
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

    def shot(self, arm=True, *, trace=0):
        if arm:
            self.f.call(self.s['x70_still_start_stream_primary'], (2, self.request, 0))
        self.calls.clear()
        r = self.f.h.call(self.s['x70_still_begin'], (self.event,), max_instructions=2_000_000_000,
                          record_stores=False, trace=trace)
        self.assertTrue(r['returned'] and r['failure'] is None, r['failure'])
        self.instructions = r['instructions']
        self.assertEqual(self.calls, ['stock'], 'stock begin runs once, after the passes')
        return r

    def word(self, name):
        return self.f.get(self.s[name])

    def expected(self, value):
        packed = self.raster[:, :WIDTH*2].reshape(HEIGHT, WIDTH // 2, 4)
        out = self.raster.copy()
        out[:, :WIDTH*2] = oracle.apply(packed, value)[0].reshape(HEIGHT, WIDTH*2)
        return out


class ShotTests(ClarityFixture):
    def test_zero_leaves_the_plane_byte_identical(self):
        self.load_plane()
        self.request_fields()
        self.shot()
        self.assertEqual(self.word('clarity_shots'), 0, 'zero never runs the pass')
        self.assertTrue(np.array_equal(self.read_plane(), self.raster))

    def test_zero_costs_nothing_and_never_reaches_core_1_or_the_scratch(self):
        """At the default the pass returns before any work: no analysis, no
        band run, no core-1 submission or per-plane cache maintenance."""
        reached, entries, maintained = [], [], []
        # The pass runner's own maintenance before the first pass: FujiMod's memory, then every plane row once.
        self.f.h.stub(self.s['FM_Core1Caches_drop'], 0, label="FujiMod's own memory by line (lib/core1-caches)")
        for name in ('FM_Caches_transfer', 'FM_Caches_transferEnclosing'):
            self.f.h.stub(self.s[name], lambda c: maintained.append((c.arg(0), c.arg(1), c.arg(2))) or 1,
                          label='Cache maintenance: recorded')
        for name in ('x70_clarity_means', 'x70_plane_bands_run', 'FM_CoreJobs_submit', 'x70_clarity_table'):
            if name not in self.s:
                continue
            self.f.h.observe(self.s[name], lambda c, name=name: reached.append(name), label=f'{name} must not run')

        # At zero the binding's latch returns no settings, so lib/still-passes skips the pass before its
        # active callback (FM_StillExr2Run). ARM32 FM_StillPass.active follows the storage and stage
        # declarations; FM_StillExr2Binding.latch follows its pass pointer.
        active = self.f.get(self.s['local_contrast_pass'] + 28)
        self.f.h.observe(active, lambda c: reached.append('active'), label='CLARITY active callback must not run')
        latch = self.f.get(self.s['FM_StillClarityExr2'] + 4)
        self.f.h.observe(latch, lambda c: entries.append((c.pc, c.reg('lr'))),
                         label='Record CLARITY latch entry and return PC')
        self.load_plane()
        self.request_fields()
        shot = self.shot(trace=65_536)
        self.assertEqual(reached, [])
        self.assertEqual(maintained, [(CACHED_PLANE, HEIGHT * PITCH, 2)], "the pass runner's clean and invalidate only")
        self.assertEqual(self.word('clarity_shots'), 0)
        self.assertEqual(len(entries), 1)
        self.assertFalse(shot['trace_truncated'])
        # Count every instruction between the latch's entry and return, including callees.
        instructions = set()
        next_entry = 0
        for pc, lr in entries:
            start = shot['trace'].index(pc, next_entry)
            end = shot['trace'].index(lr, start + 1)
            instructions.update(range(start, end))
            next_entry = start + 1
        self.assertLess(len(instructions), 5000, 'disabled Clarity costs a few lookups')
        self.assertTrue(np.array_equal(self.read_plane(), self.raster))

    def test_a_cpu0_pass_equals_the_reference_for_every_strength(self):
        for value in (-5, -2, 2, 5):
            self.setUp()
            self.assertEqual(self.decode(section(value)), 1)
            self.load_plane()
            self.request_fields()
            self.shot()
            self.assertEqual((self.word('clarity_shots'), self.word('clarity_last_status'),
                              self.word('clarity_last_width'), self.word('clarity_last_shift')),
                             (1, CPU0_ALONE, WIDTH, 5))
            actual = self.read_plane()
            self.assertEqual(int((actual != self.expected(value)).sum()), 0, value)
            self.assertFalse(np.array_equal(actual, self.raster))
            self.assertTrue(np.array_equal(actual[:, WIDTH*2:], self.raster[:, WIDTH*2:]), 'padding unchanged')
            self.instructions_by_value = getattr(self, 'instructions_by_value', {})
            self.instructions_by_value[value] = self.instructions
        print('instructions per pass on CPU0 alone:', self.instructions_by_value)

    def test_a_stalled_band_job_skips_the_shot_until_core_1_returns(self):
        """A stalled fused worker retains the prior row binding and lease."""
        core1, stalled = self.s['x70_still_fused_core1'], [1]
        self.f.h.stub(self.s['FM_CoreJobs_quarantined'], lambda c: int(c.arg(0) == core1 and stalled[0]),
                      label="Core-1 quarantine: CLARITY's band job stalled until the test releases it")
        self.assertEqual(self.decode(section(5)), 1)
        self.load_plane()
        self.request_fields()
        self.shot()
        self.assertEqual(self.word('clarity_shots'), 0, 'skip before preparing borrowed state')
        self.assertTrue(np.array_equal(self.read_plane(), self.raster))
        stalled[0] = 0                              # core 1 returned from the abandoned job
        self.shot()
        self.assertEqual((self.word('clarity_shots'), self.word('clarity_last_status')), (1, CPU0_ALONE))
        self.assertEqual(int((self.read_plane() != self.expected(5)).sum()), 0)

    def test_only_an_armed_primary_plane_gets_the_pass(self):
        self.decode(section(3))
        for fields in (dict(kind=2), dict(synchronized=0), dict(plane=PLANE + 2), dict(width=4897)):
            self.request_fields(**fields)
            self.shot()
            self.assertEqual(self.word('clarity_shots'), 0, fields)

    def test_raw_jpeg_second_encode_leaves_the_plane(self):
        """RAW+JPEG begins the same plane twice (RAF preview, then JPEG)."""
        self.f.put(self.s['ui_input_settings'] + 0x6c, 2)      # IMAGE QUALITY RAW+JPEG (ccd_raw 2)
        self.decode(section(4))
        self.load_plane()
        self.request_fields(destination=(1920, 1280))
        self.shot()
        first = self.read_plane()
        self.assertTrue(np.array_equal(first, self.expected(4)), 'the RAF preview encode applies it')
        self.request_fields()
        self.shot()
        self.assertEqual((self.word('clarity_shots'), self.word('clarity_last_status')), (1, REPEAT))
        self.assertTrue(np.array_equal(self.read_plane(), first), 'applied once per capture')

    def test_a_crop_window_and_a_16_byte_offset(self):
        """An aspect-ratio crop reads a window of the plane; only it changes, and the
        cell size follows the window (32, 16, 8 and 4 pixels, each with a partial last cell)."""
        for (x0, y0, w, h), shift in (((400, 300, 4080, 2400), 5), ((16, 4, 2392, 1592), 4),
                                      ((32, 8, 1196, 796), 3), ((0, 0, 598, 398), 2)):
            self.setUp()
            self.decode(section(-5))
            self.load_plane()
            self.request_fields(plane=PLANE + y0 * PITCH + x0, width=w, height=h)
            self.shot()
            self.assertEqual((self.word('clarity_last_width'), self.word('clarity_last_shift')), (w, shift))
            actual = self.read_plane()
            window = (slice(y0, y0 + h), slice(x0, x0 + 2 * w))
            packed = self.raster[window].reshape(h, w // 2, 4)
            expected = oracle.apply(packed, -5)[0].reshape(h, 2 * w)
            self.assertTrue(np.array_equal(actual[window], expected), ('the window is processed', shift))
            outside = np.ones(actual.shape, bool)
            outside[window] = False
            self.assertTrue(np.array_equal(actual[outside], self.raster[outside]), 'nothing outside it changes')

    def test_a_begin_without_a_start_never_runs_the_pass(self):
        self.decode(section(1))
        self.request_fields()
        self.shot()
        self.assertEqual(self.word('clarity_shots'), 1)
        self.shot(arm=False)
        self.assertEqual(self.word('clarity_shots'), 1, 'a retry of begin consumes no new arm')

    def test_local_contrast_runs_after_texture(self):
        # The linker keeps each selected pass's FM_StillExr2Entry {binding, owner, order} in
        # fm_still_pass_<order> sections, sorted by order (fm_still_exr2.h).
        first, end = self.s['__start_fm_still_pass'], self.s['__stop_fm_still_pass']
        orders = [self.f.get(entry + 8) for entry in range(first, end, 12)]
        self.assertGreater(len(orders), 1)
        self.assertEqual(orders, sorted(orders))
        self.assertIn(220, orders)

    def test_continuous_drive_applies_the_pass(self):
        self.decode(section(5))
        self.load_plane()
        self.request_fields()
        self.f.put(self.s['ui_input_settings'] + 0x10, 1)
        self.shot()
        self.assertEqual((self.word('clarity_shots'), self.word('clarity_last_status')), (1, CPU0_ALONE))
        self.assertFalse(np.array_equal(self.read_plane(), self.raster))


class SettingsTests(ClarityFixture):
    def value(self):
        return struct.unpack('<i', self.f.h.read(self.s['clarity_value'], 4))[0]

    def test_default_is_zero(self):
        self.assertEqual(self.value(), 0)
        self.assertEqual(self.encode(), (0, '{}'))

    def test_every_stored_value_loads(self):
        for value in range(-5, 6):
            text = '{"value":%d}' % value if value else '{}'
            self.assertEqual(self.decode(text), 1, text)
            self.assertEqual(self.value(), value)
            self.assertEqual(self.encode(), (0, text), '0 is omitted')

    def test_refusals(self):
        self.decode(section(4))
        for text in ('{"value":6}', '{"value":-6}', '{"value":"high"}', '{"state":"on"}', '{"strength":3}',
                     '{"extra":1}', '[]', '{"value":1,"x":2}'):
            self.assertEqual(self.decode(text), 0xffffffea, text)
        self.assertEqual(self.value(), 4, 'a refused section changes nothing')


if __name__ == '__main__':
    unittest.main()
