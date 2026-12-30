"""Compiled GL transaction with declared EGL/IRQ/clock substitutions.

The Rust driver harness executes the production ARM ownership transitions.
This exercises an unrelated copy IRQ during EGL's wait; it does not model
rolling panel scanout or claim optical tear reproduction.
"""
from pathlib import Path
import json
import struct
import unittest

from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness


class PresentTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB / 'tests/present-probe')
        cls.manifest = modtest.load_manifest(cls.build)
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in
                           ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        self.h = FirmwareHarness(firmware='x70-110',
            sections=('kernel0', 'section4', 'section5'), ram_fixture=(),
            payloads=tuple((int(r['address'], 16), (self.build / r['file']).read_bytes())
                           for r in self.manifest['regions']))
        self.results = []
        self.front, self.back, self.tiled = (self.h.alloc(256) | 0x40000000 for _ in range(3))
        self.h.stub(self.symbols['graphics_read_register_word'], 1 << 30,
                    label='explicit unrelated copy completion during EGL wait')
        self.now = 18
        self.h.stub(self.symbols['FM_TimerClock_milliseconds'], lambda c: self.now,
                    label='explicit output clock, 18 ms unless a test moves it')
        self.scanned = self.front
        self.h.stub(self.symbols['x70_compositor_scanout_uses'],
                    lambda c: int(c.arg(0) == self.scanned),
                    label='declared hardware source, independent of software flip')
        self.gpu_finish = None
        def finish(c):
            return self.gpu_finish(c) if self.gpu_finish else 0
        self.h.stub(self.symbols["gles_finish"], finish,
                    label="declared completed GPU draw before alpha resolution")
        self.h.stub(self.symbols["gles_signal_resource"], 0,
                    label="observe bounded export descriptor without submitting GPU work")
        self.queued = []
        self.h.stub(self.symbols['x70_compositor_state'], 2,
                    label='declared active compositor for queued task delivery')
        self.h.stub(self.symbols['x70_compositor_request_render'],
                    lambda c: self.queued.append(1) or 0,
                    label='observe VGLIB post; target acquired after IRQ publication')
        self.contents = []
        self.h.stub(self.symbols['x70_compositor_layer_contents'],
                    lambda c: self.contents.append(c.arg(1)) or 0,
                    label='observe staged layer source; no panel latch modeled')
        self.views = []
        self.h.stub(self.symbols['x70_compositor_layer_set'],
                    lambda c: self.views.append(struct.unpack('<8I', c.read(c.arg(1), 32))) or 0,
                    label='observe fixed full-screen viewport staging')
        self.h.stub(self.symbols['x70_compositor_release_stock_output'], 0,
                    label='isolated stock output hold release')
        self.call('gl_present_test_initialize', self.front, self.back, self.tiled)
        self.call('gl_present_test_set_copy_result', 1)

    def tearDown(self):
        path = LIB / 'out/tests/present' / (self._testMethodName + '.json')
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps({'limits': __doc__, 'calls': self.results}, indent=2) + '\n')

    def word(self, name, offset=0):
        return int.from_bytes(self.h.read(self.symbols[name] + offset, 4), 'little')

    def call(self, name, *args):
        result = self.h.call(self.symbols[name], args, max_instructions=100_000)
        self.results.append(result)
        self.assertIsNone(result['failure'])
        self.assertTrue(result['returned'])
        return result['return_value']

    def test_export_bands_keep_both_scanout_targets_current(self):
        # This descriptor-only case uses 64 rows. No GPU or pixel DMA runs.
        self.call('gl_present_test_resize', 8, 64)

        def exported(target, top, bottom):
            self.call('gl_present_test_damage', 0, top, 8, bottom)
            self.assertEqual(self.call('gl_present_test_copy_target', target), 0)
            return struct.unpack('<8I', self.h.read(
                self.symbols['gl_present_test_export_payload'], 32))

        full_back = exported(1, 8, 16)
        self.assertEqual(full_back, ((self.tiled & 0x3fffffff), (self.back & 0x3fffffff), 0, 0, 0, 1, 8, 64))
        full_front = exported(0, 24, 32)
        self.assertEqual(full_front, ((self.tiled & 0x3fffffff), (self.front & 0x3fffffff), 0, 0, 0, 1, 8, 64))
        # The back target needs both the intervening frame and this frame.
        back = exported(1, 41, 47)
        self.assertEqual(back, ((self.tiled & 0x3fffffff) + 16 * 8 * 4,
                               (self.back & 0x3fffffff) + 24 * 8 * 4, 0, 0, 0, 1, 8, 24))
        front = exported(0, 9, 15)
        self.assertEqual(front, ((self.tiled & 0x3fffffff) + 16 * 8 * 4,
                                (self.front & 0x3fffffff) + 8 * 8 * 4, 0, 0, 0, 1, 8, 40))
        # Stock can replace both buffers while GL is hidden.
        self.call('gl_present_test_invalidate_exports')
        self.assertEqual(exported(1, 16, 24), full_back)
        # A show/invalidation while EGL waits cannot be cleared by the old copy.
        self.call('gl_present_test_invalidate_in_copy', 1)
        exported(1, 24, 32)
        self.call('gl_present_test_invalidate_in_copy', 0)
        self.assertEqual(exported(1, 32, 40), full_back)

    def test_copy_irq_cannot_present_an_unfinished_export(self):
        self.assertEqual(self.call('gl_present_test_copy'), 0)
        self.assertEqual(self.word('gl_present_test_during_flip'), 0,
                         'copy IRQ made the unfinished destination visible')
        self.assertEqual(self.contents, [])
        self.assertEqual(self.word('gl_present_test_during_export_events'), 0)
        self.assertEqual(self.word('gl_present_test_events', 2 * 4), 1)
        self.assertEqual(self.call('gl_present_test_flip'), 4 | (1 << 3))
        self.assertEqual(self.word('gl_present_test_finish_count'), 1)
        self.call('gl_present_test_output')
        self.assertEqual(self.contents, [self.back])
        self.assertEqual(self.call('gl_present_test_flip'), 1)
        self.assertTrue(all(view == (0, 0, 0, 0, 8, 8, 128, 1) for view in self.views))

    def test_hidden_asset_requests_post_after_the_draw_releases_vglib(self):
        posts, asked, order = [], [], []
        self.h.stub(self.symbols['dispatch_current_task'], 73, label='the display task asks')
        self.h.stub(self.symbols['x70_menu_post'],
                    lambda c: asked.append(self.word('gl_present_test_inside_draw')) or 0,
                    label='observe the UI task post')
        self.h.stub(self.symbols['dispatch_delay_ticks'],
                    lambda c: order.append('sleep') or 0, label='observe a UI task that sleeps')
        self.h.stub(self.symbols['FM_Work_scheduleAfter'],
                    lambda c: order.append('timer') or 1, label='observe the gap given to other tasks')
        self.h.stub(self.symbols['x70_compositor_post_render'],
                    lambda c: order.append('render') or posts.append(1) or 0,
                    label='observe hidden render post')
        self.call('gl_present_test_hidden_asset_requests')
        self.assertEqual((asked, posts), ([0], []), 'a hidden draw posted itself')
        self.call('gl_present_test_follow_up')
        self.assertEqual(order, ['timer'])
        self.call('gl_present_test_follow_up_due')
        self.assertEqual((asked, order), ([0, 0], ['timer']), 'the timer posts through the UI task')
        # Another draw ended meanwhile: another gap.
        self.now += 1
        self.call('gl_present_test_follow_up_draw')
        self.assertEqual((asked, order), ([0, 0, 0], ['timer']))
        self.now += 1
        self.call('gl_present_test_follow_up_draw')
        self.assertEqual(order, ['timer', 'render'])

    def test_requests_queue_without_waiting_for_an_output_boundary(self):
        self.call('gl_present_test_requests')
        self.assertEqual(self.queued, [1])
        self.call('gl_present_test_output')
        self.assertEqual(self.queued, [1])

    def test_presentation_predicts_the_next_boundary(self):
        self.assertEqual(self.call('gl_present_test_time', 0), 36)
        self.assertEqual(self.call('gl_present_test_time', 1), 54)

    def test_opaque_tiles_are_copied_before_the_output_publishes_them(self):
        tiled = bytearray(256)
        linear = bytearray(256)
        morton_x = (0, 1, 4, 5, 16, 17, 20, 21)
        morton_y = (0, 2, 8, 10, 32, 34, 40, 42)
        for y in range(8):
            for x in range(8):
                pixel = bytes((255, x + 1, y + 1, 128))
                offset = (morton_x[x] + morton_y[7 - y]) * 4
                tiled[offset:offset + 4] = pixel
                offset = (y * 8 + x) * 4
                linear[offset:offset + 4] = pixel
        self.h.write(self.tiled, bytes(tiled))
        self.call('gl_present_test_opaque')
        self.assertEqual(self.call('gl_present_test_copy'), 0)
        self.assertEqual(self.h.read(self.back, 256), bytes(linear))
        self.assertEqual(self.contents, [])
        self.call('gl_present_test_output')
        self.assertEqual(self.contents, [self.back])

    def test_hidden_draw_that_becomes_visible_acquires_a_linear_scanout_target(self):
        pixels = bytes((255, 12, 34, 56)) * 64
        self.h.write(self.tiled, pixels)
        self.call('gl_present_test_opaque')
        self.assertEqual(self.call('gl_present_test_copy_target', 2), 0)
        self.assertEqual(self.h.read(self.back, 256), pixels)
        self.assertEqual(self.h.read(self.tiled, 256), pixels)
        self.assertEqual(self.call('gl_present_test_flip'), 4 | (1 << 3))
        self.call('gl_present_test_output')
        self.assertEqual(self.contents, [self.back])

    def test_large_opaque_export_uses_the_copy_engine(self):
        # Descriptor-only DMA substitution, as in the tall-target case.
        self.call('gl_present_test_resize', 720, 480)
        self.call('gl_present_test_damage', 0, 0, 720, 480)
        self.call('gl_present_test_opaque')
        self.assertEqual(self.call('gl_present_test_copy'), 0)
        payload = struct.unpack('<8I', self.h.read(
            self.symbols['gl_present_test_export_payload'], 32))
        self.assertEqual(payload[-2:], (720, 480))
        self.assertEqual(self.word('gl_present_test_during_flip'), 0)
        self.assertEqual(self.contents, [])
        self.call('gl_present_test_output')
        self.assertEqual(self.contents, [self.back])

    def test_hidden_draw_defers_when_both_linear_targets_are_owned(self):
        self.assertEqual(self.call('gl_present_test_copy'), 0)
        pending = self.call('gl_present_test_flip')
        self.assertEqual(self.call('gl_present_test_copy_target', 2), 0)
        self.assertEqual(self.call('gl_present_test_flip'), pending)
        self.assertEqual(self.word('gl_present_test_discarded_count'), 1)
        self.assertEqual(self.word('gl_present_test_finish_count'), 2)
        self.assertEqual(self.contents, [])

    def test_opaque_export_crosses_tile_columns(self):
        self.front, self.back, self.tiled = (self.h.alloc(512) | 0x40000000 for _ in range(3))
        self.scanned = self.front
        self.call('gl_present_test_initialize', self.front, self.back, self.tiled)
        self.call('gl_present_test_resize', 16, 8)
        source = bytes(component for y in range(8) for x in range(16)
                       for component in (255, x * 10, y * 20, x + y))
        self.h.write(self.tiled, self.tiled_pixels(source, width=16))
        self.call('gl_present_test_damage', 0, 0, 16, 8)
        self.call('gl_present_test_opaque')
        self.assertEqual(self.call('gl_present_test_copy'), 0)
        self.assertEqual(self.h.read(self.back, 512), source)

    def test_overlapping_exports_preserve_the_gap_in_an_l_shaped_union(self):
        self.front, self.back, self.tiled = (self.h.alloc(512) | 0x40000000 for _ in range(3))
        self.scanned = self.front
        self.call('gl_present_test_initialize', self.front, self.back, self.tiled)
        self.call('gl_present_test_resize', 16, 8)
        original = bytes((255, 20, 30, 40)) * 128
        self.h.write(self.tiled, self.tiled_pixels(original, width=16))
        self.call('gl_present_test_damage', 0, 0, 16, 8)
        self.call('gl_present_test_opaque')
        for target in (1, 0):
            self.assertEqual(self.call('gl_present_test_copy_target', target), 0)

        expected = bytearray(original)
        for y in range(8):
            expected[y * 64:y * 64 + 32] = bytes((255, 50, 60, 70)) * 8
        self.h.write(self.tiled, self.tiled_pixels(expected, width=16))
        self.call('gl_present_test_damage', 0, 0, 8, 8)
        self.call('gl_present_test_opaque')
        self.assertEqual(self.call('gl_present_test_copy_target', 1), 0)

        expected[:128] = bytes((255, 80, 90, 100)) * 32
        source = bytearray(expected)
        # The union's bounding box includes this unreported scratch change.
        source[7 * 64 + 32:8 * 64] = bytes((255, 200, 210, 220)) * 8
        self.h.write(self.tiled, self.tiled_pixels(source, width=16))
        self.call('gl_present_test_damage', 0, 0, 16, 2)
        self.call('gl_present_test_opaque')
        for target in (1, 0):
            self.assertEqual(self.call('gl_present_test_copy_target', target), 0)
        self.assertEqual(self.h.read(self.front, 512), expected)
        self.assertEqual(self.h.read(self.back, 512), expected)

    def test_idle_copy_catches_up_only_a_free_target_without_publishing(self):
        pixels = bytes((255, 21, 43, 65)) * 64
        sentinel = bytes((255, 100, 110, 120)) * 64
        self.h.write(self.front, sentinel)
        self.h.write(self.tiled, self.tiled_pixels(pixels))
        self.call('gl_present_test_opaque')
        self.assertEqual(self.call('gl_present_test_copy'), 0)
        pending = self.call('gl_present_test_flip')
        self.call('gl_present_test_damage', 0, 0, 0, 0)
        self.call('gl_present_test_opaque')
        # Front is scanned and back is pending: neither can be touched.
        self.assertEqual(self.call('gl_present_test_idle_copy'), 0)
        self.assertEqual(self.h.read(self.front, 256), sentinel)
        self.assertEqual(self.call('gl_present_test_flip'), pending)
        self.call('gl_present_test_output')
        # Software has flipped; hardware still scans front until its publisher returns.
        self.assertEqual(self.call('gl_present_test_idle_copy'), 0)
        self.assertEqual(self.h.read(self.front, 256), sentinel)
        self.scanned = self.back
        self.assertEqual(self.call('gl_present_test_idle_copy'), 0)
        self.assertEqual(self.h.read(self.front, 256), pixels)
        self.assertEqual(self.call('gl_present_test_flip'), 1)
        self.assertEqual(self.contents, [self.back])

    def test_cached_export_claims_after_gpu_completion_and_cleans_before_publication(self):
        events = []
        pixels = bytes((255, 21, 43, 65)) * 64

        def finish(c):
            self.h.write(self.tiled, pixels)
            events.append('gpu finished')
            return 0

        def claim(c):
            self.assertIn('gpu finished', events)
            self.assertEqual(c.arg(1), 256)
            events.append(('claim', c.arg(0)))
            return c.arg(0) & ~0x40000000

        def release(c):
            # Both cached aliases retire by line; the destination first, with the copied pixels.
            self.assertEqual((c.arg(1), c.arg(2)), (256, 2))
            self.assertEqual(self.h.read(self.back, 256), pixels)
            self.assertEqual(self.contents, [])
            if 'cpu published' not in events:
                events.append('cpu published')
            return 1

        self.gpu_finish = finish
        self.h.stub(self.symbols['FM_Caches_claim'], claim,
                    label='observe exclusive cache claims and return cached aliases')
        self.h.stub(self.symbols['FM_Caches_transfer'], release,
                    label='retire both cached aliases with completed pixels before publication')
        self.call('gl_present_test_opaque')
        self.assertEqual(self.call('gl_present_test_copy'), 0)
        self.assertEqual(events, ['gpu finished', ('claim', self.back),
                                  ('claim', self.tiled), 'cpu published'])
        self.call('gl_present_test_output')
        self.assertEqual(self.contents, [self.back])

    def test_opaque_exports_accumulate_disjoint_changes_for_each_target(self):
        original = bytes((255, 20, 30, 40)) * 64
        self.h.write(self.tiled, self.tiled_pixels(original))
        self.call('gl_present_test_opaque')
        for target in (1, 0):
            self.call('gl_present_test_copy_target', target)
        source = bytearray(original)

        def change(target, row, pixel):
            source[row * 32:(row + 1) * 32] = pixel * 8
            self.h.write(self.tiled, self.tiled_pixels(source))
            self.call('gl_present_test_damage', 0, row, 8, row + 1)
            self.call('gl_present_test_opaque')
            self.assertEqual(self.call('gl_present_test_copy_target', target), 0)

        change(1, 1, bytes((255, 60, 70, 80)))
        change(0, 5, bytes((255, 90, 100, 110)))
        expected = bytes(source)
        # A scratch change outside the reported damage must not reach scanout.
        source[3 * 32:4 * 32] = bytes((255, 200, 210, 220)) * 8
        self.h.write(self.tiled, self.tiled_pixels(source))
        self.call('gl_present_test_damage', 0, 1, 8, 2)
        self.call('gl_present_test_opaque')
        self.assertEqual(self.call('gl_present_test_copy_target', 1), 0)
        self.assertEqual(self.h.read(self.front, 256), expected)
        self.assertEqual(self.h.read(self.back, 256), expected)

    def test_premultiplied_export_is_straight_before_publication(self):
        # 60% white drawn onto transparent black stores (153,153,153,153).
        self.call('gl_present_test_premultiplied')
        pixel = bytes((153, 153, 153, 153))
        self.h.write(self.back, pixel * 64)
        self.h.write(self.tiled, pixel * 64)
        self.assertEqual(self.call('gl_present_test_copy'), 0)
        self.assertEqual(self.h.read(self.back, 256), bytes((153, 255, 255, 255)) * 64)
        self.assertEqual(self.h.read(self.tiled, 256), bytes((153, 255, 255, 255)) * 64)
        # The camera-verified straight-alpha plane now produces source-over.
        for background in (0, 40, 200):
            actual = (255 * 153 + background * 102 + 127) // 255
            self.assertEqual(actual, round(153 + background * .4))
        self.h.write(self.back, bytes(256))
        self.call('gl_present_test_retained')
        self.assertEqual(self.h.read(self.back, 256), bytes((153, 255, 255, 255)) * 64)
        self.assertEqual(self.h.read(self.tiled, 256), bytes((153, 255, 255, 255)) * 64)

    @staticmethod
    def tiled_pixels(linear, width=8):
        result = bytearray(len(linear))
        for y in range(8):
            row = 7 - y
            for x in range(width):
                offset = ((x & ~7) * 8 + sum(((x >> bit & 1) << (2 * bit)) |
                             ((row >> bit & 1) << (2 * bit + 1)) for bit in range(3))) * 4
                result[offset:offset + 4] = linear[(y * width + x) * 4:(y * width + x + 1) * 4]
        return bytes(result)

    def test_resolve_touches_only_repainted_pixels(self):
        self.call('gl_present_test_premultiplied')
        self.call('gl_present_test_damage', 1, 1, 2, 2)
        previous = bytes((128, 100, 100, 100)) * 64
        source = bytearray(previous)
        source[36:40] = bytes((153, 153, 153, 153))
        self.h.write(self.tiled, self.tiled_pixels(source))
        self.call('gl_present_test_copy')
        expected = bytearray(previous)
        expected[36:40] = bytes((153, 255, 255, 255))
        self.assertEqual(self.h.read(self.back, 256), expected)
        self.assertEqual(self.h.read(self.tiled, 256), self.tiled_pixels(expected))

    def test_export_preserves_alpha_and_overlapping_color(self):
        self.call('gl_present_test_premultiplied')
        # Transparent, opaque, then 50% red over 60% white (quantized).
        source = bytes((0, 9, 8, 7, 255, 37, 91, 143, 204, 76, 76, 204, 1, 1, 0, 0))
        expected = bytes((0, 0, 0, 0, 255, 37, 91, 143, 204, 95, 95, 255, 1, 255, 0, 0))
        self.h.write(self.back, source * 16)
        self.h.write(self.tiled, self.tiled_pixels(source * 16))
        self.call('gl_present_test_copy')
        self.assertEqual(self.h.read(self.back, 256), expected * 16)
        # The stacked color over gray 20 remains source-over within one LSB.
        for color, ideal in zip((255, 95, 95), (208, 80.5, 80.5)):
            self.assertLessEqual(abs((color * 204 + 20 * 51 + 127) // 255 - ideal), 1)

    def test_failed_export_never_presents(self):
        self.call('gl_present_test_set_copy_result', 0)
        self.assertNotEqual(self.call('gl_present_test_copy'), 0)
        self.call('gl_present_test_output')
        self.assertEqual(self.contents, [])
        self.assertEqual(self.call('gl_present_test_flip'), 0)

    def test_hide_during_export_does_not_leave_a_visible_flip(self):
        self.call('gl_present_test_hide_in_copy')
        self.assertEqual(self.call('gl_present_test_copy'), 0)
        self.assertEqual(self.call('gl_present_test_flip'), 0)
        self.assertEqual(self.contents, [])

    def test_stock_graphics_reset_does_not_pin_stale_private_handles(self):
        # Hardware capture, 2026-11-10: the saved ES context was absent
        # from display->contexts, while stock's new VG context was live.
        self.call('gl_present_test_context_lifetime', 1)
        destroyed = []
        bound = []
        self.h.stub(self.symbols['egl_make_current'],
                    lambda c: bound.append(c.arg(3)) or 1,
                    label='declared successful unbind of the rebuilt EGL display')
        for name in ('egl_destroy_registered_context', 'egl_destroy_registered_surface'):
            self.h.stub(self.symbols[name],
                        lambda c: destroyed.append(c.arg(1)) or 0,
                        label='revoked handles are absent; destruction would return BAD_CONTEXT/BAD_SURFACE')
        self.assertEqual(self.call('gl_present_test_release_private'), 0)
        self.assertEqual(self.call('gl_present_test_private_live'), 0)
        self.assertEqual(destroyed, [])
        self.assertEqual(bound, [0])
        self.h.unstub(self.symbols['x70_compositor_state'])
        self.h.stub(self.symbols['x70_compositor_state'], 0,
                    label='stock display restored after failed private frame')
        for name in ('x70_compositor_release_timing', 'x70_compositor_render_exclusive',
                     'x70_compositor_layer_destroy', 'x70_spare_memory_release'):
            self.h.stub(self.symbols[name], 0, label='declared retired display resource: '+name)
        self.call('gl_present_test_finish_close')
        self.assertEqual(self.call('gl_present_test_state'), 4)  # failure is available for the owner to observe
        self.call('gl_present_test_close')
        self.assertEqual(self.call('gl_present_test_state'), 0)
        self.assertEqual(self.call('gl_present_test_released'), 1)

    def test_registered_private_handles_are_still_destroyed(self):
        self.call('gl_present_test_context_lifetime', 0)
        destroyed = []
        self.h.stub(self.symbols['gles_device_get_backend_object'], 0,
                    label='isolated teardown has no allocated VGLIB command mapping')
        self.h.stub(self.symbols['egl_make_current'], 1,
                    label='declared current private EGL context and successful unbind')
        for name in ('egl_destroy_registered_context', 'egl_destroy_registered_surface'):
            self.h.stub(self.symbols[name],
                        lambda c: destroyed.append(c.arg(1)) or 1,
                        label='declared successful destruction of a registered private object')
        self.assertEqual(self.call('gl_present_test_release_private'), 0)
        self.assertEqual(self.call('gl_present_test_private_live'), 0)
        self.assertEqual(len(destroyed), 2)

    def test_hardware_source_is_not_free_before_register_publication(self):
        self.call('gl_present_test_copy')
        self.call('gl_present_test_continuous')
        self.call('gl_present_test_output')
        self.assertEqual(self.queued, [1])
        # The staged front has changed, but the publisher has yet to write
        # registers. The previous hardware source is still being read.
        self.assertEqual(self.call('gl_present_test_free_target'), 3)
        self.scanned = self.back
        self.assertEqual(self.call('gl_present_test_free_target'), 0)


if __name__ == '__main__':
    unittest.main()
