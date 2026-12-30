"""Compiled compositor API and stock shadow setters through FirmwareHarness."""
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[2] / 'screen/exr2'
ROOT = LIB.parents[4]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests import shared_words
from emulator.scanout import register_banks
from tools.emulator.prepare.core_devices import scanout
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source


def build_client():
    build = modtest.runtime(LIB / 'tests/probe')
    manifest = modtest.load_manifest(build)
    with (build / 'mods.elf').open('rb') as stream:
        symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
    return build, manifest, symbols


class CompositorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build, cls.manifest, cls.symbols = build_client()

    def setUp(self):
        self.results = []
        self.h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5'), ram_fixture=(),
            payloads=tuple((int(r['address'], 16), (self.build / r['file']).read_bytes())
                           for r in self.manifest['regions']),
            patches=shared_words.patches(self.manifest['words'], ('kernel0', 'section4', 'section5')),
            devices=(scanout(0x20000000),))
        self.saved = self.symbols['display_saved_bank'] + 0x1a4
        self.input = self.symbols['display_input_bank'] + 0x23c
        self.h.write(self.input + 0x234, struct.pack('<2I', 720, 480))
        self.h.write(self.symbols['display_input_bank'] + 0x234, struct.pack('<2I', 1920, 1080))
        self.runtime = self.symbols['display_runtime_bank'] + 0x58
        self.h.write(self.runtime + 0x54, b'\x01')
        self.h.write(self.saved + 0x10, struct.pack('<I', (719 << 16) | 479))
        self.h.write(0xc96ec4, struct.pack('<I', 1))
        self.subscriptions, self.cancellations = [], []
        self.subscription_status = 0
        def subscribe(c):
            self.subscriptions.append(struct.unpack('<4I', c.read(c.arg(0), 16)))
            c.write(c.arg(1), struct.pack('<I', 321))
            return self.subscription_status
        self.h.stub(self.symbols['display_schedule_request'], subscribe,
                    label='isolated timing subscription; RustBoard executes stock registrar and IRQ0x37')
        self.h.stub(self.symbols['display_cancel_scheduled_request'],
                    lambda c: self.cancellations.append(c.arg(0)) or 0,
                    label='isolated timing cancellation; RustBoard executes stock removal')
        self.applied, self.stock_applies, self.graphics_applies = [], [], []
        self.order, self.redraws = [], []
        self.update_requested = False
        def apply(c):
            self.graphics_applies.append(1)
            self.order.append('apply')
            self.applied.append(1)
            return 0
        def redraw(c):
            self.order.append('redraw')
            self.redraws.append(c.arg(0))
            return 0
        self.h.stub(self.symbols['x70_compositor_publish_graphics'], apply,
                    label='isolated graphics MMIO boundary; RustBoard executes the real publisher')
        def request_update(c):
            self.assertEqual(c.arg(1), 0, 'owned update must not overwrite stock callbacks')
            self.update_requested = True
            c.write(self.symbols['display_runtime_bank'] + c.arg(0) * 0x58 + 0xc,
                    struct.pack('<I', 1))
            return 0
        self.h.stub(self.symbols['display_queue_secondary_callbacks'], request_update,
                    label='explicit native update request; real scheduler exercised by cold boot')
        def stock_apply(c):
            self.stock_applies.append(c.arg(0))
            if self.update_requested:
                self.update_requested = False
                self.order.append('apply')
                self.applied.append(1)
            return 0
        self.h.stub(0x962d54, stock_apply,
                    label='observe complete native image writer at stock output event')
        self.h.stub(self.symbols['playback_post_event_41e9'], redraw,
                    label='isolated stock overlay redraw queue; RustBoard executes native UILIB delivery')
        self.elapsed_ms = 1234
        self.h.stub(self.symbols['dispatch_elapsed_milliseconds'], lambda c: self.elapsed_ms,
                    label='explicit wrapping guest clock fixture; RustBoard uses native timer')
        def get_ticks(c):
            c.write(c.arg(0), struct.pack('<i', 0))
            return 0
        self.h.stub(self.symbols['dispatch_get_ticks'], get_ticks,
                    label='explicit tick origin; the hold start is measured by elapsed_ms')
        self.locks = []
        for name in ('vglib_lock', 'vglib_unlock'):
            self.h.stub(self.symbols[name], lambda c, name=name: self.locks.append(name) or 0,
                        label='isolated VGLIB task mutex boundary; RustBoard executes stock semaphore')
        self.renders = []
        self.h.stub(self.symbols['vglib_update_display_surfaces'], lambda c: self.renders.append(1) or 0,
                    label='isolated stock renderer boundary; RustBoard executes real renderer')

    def call(self, name, *args):
        result = self.h.call(self.symbols[name] if isinstance(name, str) else name, args, max_instructions=200_000)
        self.results.append(result)
        self.assertTrue(result['returned'], result.get('failure'))
        return result['return_value']

    def test_resident_timing_survives_display_hides(self):
        self.assertEqual(self.call('x70_compositor_retain_timing'), 0)
        self.assertEqual(len(self.subscriptions), 1)
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.call('x70_compositor_frame_boundary')
        self.assertEqual(self.applied, [])
        self.layer(); self.view(0)
        self.assertEqual(self.call('x70_compositor_open', 720, 480, 0, 0), 0)
        self.commit()
        self.call('x70_compositor_close'); self.commit()
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.assertEqual(self.cancellations, [])
        self.assertEqual(self.call('x70_compositor_open', 720, 480, 0, 0), 0)
        self.commit()
        self.assertEqual(len(self.subscriptions), 1)
        self.call('x70_compositor_close'); self.commit()
        self.call('x70_compositor_release_timing')
        self.assertEqual(self.cancellations, [321])

    def test_scanout_source_reads_published_hardware_not_the_next_stock_index(self):
        pixels = self.symbols['compositor_test_pixels']
        self.layer(); self.view(0); self.open()
        self.h.unstub(0x962d54)  # execute the complete stock image writer
        self.commit()
        self.assertEqual(self.call('x70_compositor_scanout_uses', pixels), 1)
        self.assertEqual(self.call('x70_compositor_scanout_uses',
                                   self.symbols['compositor_test_header']), 0)

    def test_frame_completion_observer_runs_after_successful_stock_render(self):
        callback = self.symbols['compositor_test_waiter']
        self.assertEqual(self.call('x70_compositor_observe_frame_complete', 0), 0xffffffea)
        self.assertEqual(self.call('x70_compositor_observe_frame_complete', callback), 0)
        self.assertEqual(self.call('x70_compositor_observe_frame_complete', callback), 0)
        self.h.unstub(self.symbols['vglib_update_display_surfaces'])
        def render(c):
            self.assertEqual(self.word(self.symbols['compositor_test_waiters']), 0)
            return 0
        self.h.stub(self.symbols['vglib_update_display_surfaces'], render,
                    label='successful completed stock frame before retirement observer')
        self.call('x70_compositor_stock_render')
        self.assertEqual(self.word(self.symbols['compositor_test_waiters']), 1)
        self.h.unstub(self.symbols['vglib_update_display_surfaces'])
        self.h.stub(self.symbols['vglib_update_display_surfaces'], -1,
                    label='failed stock frame must not retire resources')
        self.call('x70_compositor_stock_render')
        self.assertEqual(self.word(self.symbols['compositor_test_waiters']), 1)

    def test_retirement_job_runs_once_after_display_close(self):
        self.h.stub(self.symbols['vglib_send_parameters'], 0,
                    label='declared VGLIB queue; test explicitly drains its frame request')
        callback = self.symbols['compositor_test_waiter']
        self.layer(); self.view(0); self.open(); self.commit()
        self.assertEqual(self.call('x70_compositor_post_render', callback, 0), 0)
        self.assertEqual(self.call('x70_compositor_post_render', callback, 0), 0)
        self.assertEqual(self.call('x70_compositor_post_render', callback, 1), 0xfffffff0)
        self.call('x70_compositor_close')
        self.commit()
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.assertEqual(self.word(self.symbols['compositor_test_waiters']), 0)
        self.call('x70_compositor_stock_render')
        self.call('x70_compositor_stock_render')
        self.assertEqual(self.word(self.symbols['compositor_test_waiters']), 1)
        self.assertEqual(self.renders, [1, 1])

    def test_bitmap_retirement_checks_both_output_shadows_and_exclusive_ownership(self):
        pixels = self.symbols['compositor_test_pixels']
        for engine in range(2):
            context = self.symbols['display_saved_bank'] + engine * 0x1a4
            self.h.write(context + 0xa0, struct.pack('<I', 1 << 12))
            self.h.write(context + 0xb0 + 3 * 16, struct.pack('<I', (pixels + 32) | 0x40000000))
            self.assertEqual(self.call('x70_compositor_bitmap_in_use', pixels, 64), 1)
            self.h.write(context + 0xa0, bytes(4))
            self.assertEqual(self.call('x70_compositor_bitmap_in_use', pixels, 64), 0)
        self.open()
        self.assertEqual(self.call('x70_compositor_bitmap_in_use', pixels, 64), 1)

    def layer(self, width=480, height=960, pitch=2048):
        return self.call('x70_compositor_layer_create', self.symbols['compositor_test_pixels'], pitch, width, height)

    def view(self, layer, x=0, y=0, sx=0, sy=0, w=480, h=480, alpha=128, visible=1):
        ptr = self.h.alloc(32, data=struct.pack('<4i4I', x, y, sx, sy, w, h, alpha, visible))
        return self.call('x70_compositor_layer_set', layer, ptr)

    def open(self, callback=0):
        self.assertEqual(self.call('x70_compositor_open', 720, 480, callback, 0), 0)
        self.assertEqual(self.locks[-2:], ['vglib_lock', 'vglib_unlock'])

    def commit(self):
        self.call('x70_compositor_frame_boundary')  # pacing only
        engine = self.word(self.symbols['compositor'] + 16)
        self.call('x70_compositor_apply_saved', engine)  # native image event

    def word(self, address):
        return int.from_bytes(self.h.read(address, 4), 'little')

    def display_registers(self, engine):
        return register_banks(self.h.board)[engine]

    def test_verified_hooks_and_pass_through(self):
        self.assertNotEqual(self.word(0x963a40), 0xebfffcc3)
        hooks = [row for row in self.manifest['words']
                 if row['mod'] in ('compositor-test', 'lib-compositor')]
        self.assertEqual(len(hooks), 3)  # renderer and both output commits
        self.call(0x963a34)
        self.assertEqual(self.stock_applies, [1])
        self.assertEqual(self.applied, [])
        self.call('x70_compositor_stock_render')
        self.assertEqual(self.renders, [1])

    def test_stock_frame_reads_displayed_osd_for_live_view_source(self):
        screen = self.h.alloc(12)
        pixels = self.symbols['compositor_test_pixels']
        self.h.write(self.symbols['render_state'] + 0x80, struct.pack('<i', 8))
        self.h.write(self.saved + 0xa0, struct.pack('<I', 1 << 12))
        self.h.write(self.saved + 0xa7, b'\x80')
        self.h.write(self.saved + 0xdc, struct.pack('<I', (719 << 16) | 479))
        self.h.write(self.saved + 0xe0, struct.pack('<I', pixels & 0x3fffffff))
        self.h.write(self.input + 0x30, bytes(4))
        actual = self.call('x70_compositor_stock_frame', screen, screen + 4, screen + 8)
        self.assertEqual(actual, pixels | 0x40000000,
                         (hex(self.word(self.saved + 0xa0)),
                          hex(self.word(self.saved + 0xdc)),
                          hex(self.word(self.saved + 0xe0)),
                          self.h.read(self.saved + 0xa7, 1).hex(),
                          hex(self.word(self.input + 0x30))))
        self.assertEqual(self.h.read(screen, 12), struct.pack('<III', 720, 480, 720 * 4))
        self.h.write(self.saved + 0xa0, bytes(4))
        self.assertEqual(self.call('x70_compositor_stock_frame', screen, screen + 4, screen + 8), 0)

    def test_output_clock_only_arms_the_native_plane_commit(self):
        self.layer(); self.view(0); self.open(self.symbols['compositor_test_frame'])
        self.call('x70_compositor_frame_boundary')
        self.assertEqual(self.applied, [], 'kind-0 clock wrote plane registers mid-scan')
        self.assertEqual(self.word(self.symbols['compositor_test_frames']), 0)
        self.call('x70_compositor_apply_saved', 0)
        self.assertEqual(self.word(self.symbols['compositor_test_frames']), 0,
                         'another engine consumed the selected output clock')
        self.call('x70_compositor_apply_saved', 1)
        self.assertEqual(self.word(self.symbols['compositor_test_frames']), 1)
        self.assertEqual(self.graphics_applies, [], 'owned output bypassed stock plane writer')
        self.assertEqual(self.stock_applies, [0, 1])
        # Multiple THROUGH events between output ticks must not advance motion.
        self.call('x70_compositor_apply_saved', 1)
        self.assertEqual(self.word(self.symbols['compositor_test_frames']), 1)

    def test_held_native_updates_keep_the_armed_frame_and_close_waits_for_commit(self):
        self.layer(); self.view(0); self.open(self.symbols['compositor_test_frame'])
        for _ in range(3):
            self.call('x70_compositor_frame_boundary')
        self.h.write(self.runtime + 0x10, struct.pack('<I', 1))
        self.call('x70_compositor_apply_saved', 1)
        self.assertEqual(self.word(self.symbols['compositor_test_frames']), 0)
        self.assertEqual(self.call('x70_compositor_state'), 1)
        self.h.write(self.runtime + 0x10, bytes(4))
        self.call('x70_compositor_apply_saved', 1)
        self.assertEqual(self.word(self.symbols['compositor_test_frames']), 1,
                         'held clock was lost or advanced more than one frame')
        self.assertEqual(self.call('x70_compositor_state'), 2)
        self.call('x70_compositor_close')
        self.call('x70_compositor_frame_boundary')
        self.assertEqual(self.call('x70_compositor_state'), 3,
                         'close retired buffers before the native restore')
        self.assertEqual(self.redraws, [])
        self.call('x70_compositor_apply_saved', 1)
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.assertEqual(self.redraws, [2])
        self.assertEqual(self.graphics_applies, [])

    def test_timing_subscription_paces_the_native_commit(self):
        self.open(self.symbols['compositor_test_frame'])
        self.assertEqual(self.subscriptions, [(self.symbols['x70_compositor_frame_boundary'], 1, 2, 0)])
        for _ in range(7):
            self.call(0x963a34)
        self.assertEqual(self.word(self.symbols['compositor_test_frames']), 0)
        stock_count = len(self.stock_applies)
        self.commit()
        self.assertEqual(len(self.stock_applies), stock_count + 1, 'owned frame missed native image commit')
        self.assertEqual(self.word(self.symbols['compositor_test_frames']), 1)
        for _ in range(5):
            self.call(0x963a34)
        self.assertEqual(self.word(self.symbols['compositor_test_frames']), 1)
        self.call('x70_compositor_close'); self.commit()
        self.assertEqual(self.cancellations, [])
        self.commit()  # persistent callback is inert after restoration
        self.assertEqual(self.word(self.symbols['compositor_test_frames']), 1)
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.assertEqual(self.cancellations, [321])
        self.call('x70_compositor_state')
        self.assertEqual(self.cancellations, [321])

    def test_failed_timing_registration_cancels_inserted_entry(self):
        self.subscription_status = -255
        self.assertEqual(self.call('x70_compositor_open', 720, 480, 0, 0), 0xffffffff)
        self.assertEqual(self.cancellations, [321])
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.assertEqual(self.locks[-1], 'vglib_unlock')

    def test_interrupt_stock_commit_notification_is_deferred_to_owner(self):
        expected_groups = bytes((index * 13 + 7) & 255 for index in range(0x98))
        self.h.write(self.saved + 0x50, expected_groups)
        result = self.h.call(
            self.symbols['x70_compositor_note_stock_commit'], (1,), cpsr=0xd2,
            max_instructions=1000)
        self.results.append(result)
        self.assertTrue(result['returned'], result.get('failure'))
        self.assertLess(result['instructions'], 1000,
                        'IRQ-side stock commit notification did not return')

        self.layer(); self.view(0); self.open(); self.commit()
        self.h.write(self.saved + 0x50, bytes(0x98))
        self.call('x70_compositor_close'); self.commit()
        self.assertEqual(self.h.read(self.saved + 0x50, 0x98), expected_groups)

    def test_graphics_publication_matches_stock_and_preserves_video_completions(self):
        masks = {0: 0x0ff00000, 4: 0x3c, 8: 0xff0}
        for g in range(2):
            masks.update({0x34+g*0x50: 0xffffffff, 0x40+g*0x50: 0xffffffff,
                          0xe0+g*4: 0xffffffff})
            for c in range(4):
                masks.update({o+g*0x50+c*4: 0xffffffff for o in (0x44,0x54,0x64,0x74)})
        for option in (0, 1):
            for vertical, horizontal in ((0, 0), (7, 9), (7, -9)):
                with self.subTest(option=option, vertical=vertical, horizontal=horizontal):
                    self.setUp()
                    self.h.unstub(self.symbols['x70_compositor_publish_graphics'])
                    self.h.unstub(0x962d54)
                    self.h.write(self.saved, bytes(0x1a4))
                    self.h.write(self.saved+0x50, bytes((i*13+7)&255 for i in range(0x98)))
                    self.h.write(self.saved, struct.pack('<I', 0x0a100110))
                    self.h.write(self.saved+8, struct.pack('<I', 0x310))
                    self.h.write(self.input+0x14, struct.pack('<8I', *[0x100020+i*0x10001 for i in range(8)]))
                    self.h.write(self.input+0x34, struct.pack('<iiI', vertical, horizontal, 0x3f))
                    self.h.write(self.symbols['display_context_selection']+1, bytes([option]))
                    self.h.write(self.runtime+0xc, struct.pack('<I', 1))
                    self.h.write(self.runtime+0x24, struct.pack('<I', self.symbols['compositor_test_waiter']))
                    runtime = self.h.read(self.runtime, 0x58)
                    waits = self.word(self.symbols['compositor_test_waiters'])
                    self.call('x70_compositor_publish_graphics', 1)
                    published = self.display_registers(1)
                    self.assertEqual(self.h.read(self.runtime, 0x58), runtime)
                    self.assertEqual(self.word(self.symbols['compositor_test_waiters']), waits)
                    self.assertEqual(set(published), set(masks))
                    self.call(0x962d54, 1)  # original routine, real completion queue
                    for offset, mask in masks.items():
                        self.assertEqual(published[offset]&mask, self.display_registers(1)[offset]&mask,
                                         f'graphics register {offset:#x}')
                    self.assertEqual(self.word(self.symbols['compositor_test_waiters']), waits+1)

    def test_hdmi_timing_selects_engine_0(self):
        # Stock HDMI playback (a RAM capture):
        # timing word 0xc96ec4 = 0, engine 0 initialized, canvas 1920x1080,
        # group 1 scale codes 2x (register 8 = 0x500).
        self.h.unstub(0x962d54)  # execute the complete stock image writer
        saved0 = self.symbols['display_saved_bank']
        self.h.write(0xc96ec4, struct.pack('<I', 0))
        self.assertEqual(self.call('x70_compositor_open', 720, 480, 0, 0), 0xffffffff,
                         'engine 0 is not initialized')
        self.h.write(self.symbols['display_runtime_bank'] + 0x54, b'\x01')
        self.h.write(saved0 + 0x10, struct.pack('<I', (1919 << 16) | 1079))
        self.h.write(saved0 + 8, struct.pack('<I', 0x500))
        self.h.write(saved0 + 3, bytes([0x0b]))
        lcd = self.h.read(self.saved, 0x1a4)
        self.assertEqual(self.layer(), 0)
        self.view(0, x=700, y=20, w=128, h=64)
        self.assertEqual(self.call('x70_compositor_open', 1921, 480, 0, 0), 0xffffffff)
        self.assertEqual(self.call('x70_compositor_open', 960, 540, 0, 0), 0)
        self.assertEqual(self.word(self.symbols['compositor'] + 16), 0)  # compositor.engine
        self.commit()
        group1 = saved0 + 0x50 + 0x4c
        self.assertEqual(self.word(group1 + 4) & 0x1111, 0x1000)                 # window 3
        self.assertEqual(self.word(group1 + 0x14 + 16 * 3) & 0x3fffffff,       # window 3 source
                         self.symbols['compositor_test_pixels'] & 0x3fffffff)
        self.assertEqual(self.word(self.symbols['display_input_bank'] + 0x24 + 12), (700 << 16) | 20)
        engine0 = self.display_registers(0)
        self.assertEqual(engine0[0x90] & 0x1111, 0x1000)
        self.assertEqual(engine0[0xa0], (700 << 16) | 20)
        self.assertEqual(engine0[0xb0], (127 << 16) | 63)
        self.assertEqual(engine0[0x08] & 0xff0, 0x500)
        self.assertEqual(engine0[0x00] & 0x0ff00000, 0x0b000000)
        self.assertEqual(self.display_registers(1), {}, 'HDMI session wrote the LCD bank')
        self.assertEqual(self.h.read(self.saved, 0x1a4), lcd, 'HDMI session changed the LCD shadow')

    def test_four_group1_windows_keep_stock_format(self):
        # Stock's OSD format: group 1 control mode 1, source format 11 (saved[3]).
        self.h.write(self.saved + 3, bytes([0x5b]))
        self.h.write(self.saved + 0x50 + 0x4c, bytes([0x21]))
        group0 = self.h.read(self.saved + 0x50, 0x4c)
        for i in range(4):
            self.assertEqual(self.layer(), i)
            self.assertEqual(self.view(i, x=i * 5, y=i * 3, sx=2, sy=10, w=100, h=80, alpha=16 * (i + 1)), 0)
        self.assertEqual(self.layer(), 0xffffffff)
        self.open()
        self.commit()
        self.assertEqual(self.call('x70_compositor_state'), 2)
        base = self.saved + 0x50 + 0x4c
        self.assertEqual(self.h.read(self.saved + 3, 1), bytes([0x5b]))
        self.assertEqual(self.h.read(base, 1), bytes([0x21]))
        self.assertEqual(self.h.read(self.saved + 0x50, 0x4c), group0)
        self.assertEqual(self.word(base + 4) & 0x1111, 0x1111)
        for slot in range(4):
            window = 3 - slot   # slot 0 is the bottom: the highest window number
            self.assertEqual(self.word(self.input + 0x24 + 4 * window), (slot * 5 << 16) | slot * 3)
            self.assertEqual(self.word(base + 0x10 + 16 * window), (99 << 16) | 79)
            self.assertEqual(self.word(base + 0x14 + 16 * window) & 0x3fffffff,
                             (self.symbols['compositor_test_pixels'] & 0x3fffffff) + 10 * 2048 + 8)
            self.assertEqual(self.word(base + 0x18 + 16 * window) & 0xfff, 412)
            self.assertEqual(self.h.read(base + 8 + window, 1), bytes([16 * (slot + 1)]))

    def test_manual_windows_leave_group1_to_the_caller_for_one_session(self):
        self.layer()
        self.view(0, x=40, y=50, w=100, h=80)
        base = self.saved + 0x50 + 0x4c
        self.h.write(base + 4, struct.pack('<I', 0x32100110))     # caller's group 1 enables
        caller = self.h.read(base, 0x4c)
        self.assertEqual(self.call('x70_compositor_manual_windows'), 0)
        self.open(); self.commit()
        self.assertEqual(self.call('x70_compositor_manual_windows'), 0xffffffff)  # only while closed
        self.assertEqual(self.h.read(base, 0x4c), caller)
        self.assertEqual(self.applied, [1])
        self.call('x70_compositor_close'); self.commit()
        self.assertEqual(self.call('x70_compositor_state'), 0)
        # The next session publishes layers again.
        self.open(); self.commit()
        self.assertEqual(self.word(base + 4) & 0x1111, 0x1000)
        self.assertEqual(self.word(self.input + 0x30), (40 << 16) | 50)

    def test_negative_screen_and_source_clipping(self):
        self.layer()
        self.view(0, x=-20, y=-30, sx=5, sy=10, w=100, h=80)
        self.open()
        self.commit()
        self.assertEqual(self.word(self.input + 0x30), 0)
        self.assertEqual(self.word(self.saved + 0xdc), (79 << 16) | 49)
        self.assertEqual(self.word(self.saved + 0xe0) & 0x3fffffff,
                         (self.symbols['compositor_test_pixels'] & 0x3fffffff) + 40 * 2048 + 25 * 4)
        self.call('x70_compositor_close'); self.commit()
        self.view(0, x=10, y=20, sx=-5, sy=-6, w=100, h=80)
        self.open(); self.commit()
        self.assertEqual(self.word(self.input + 0x30), (15 << 16) | 26)
        self.assertEqual(self.word(self.saved + 0xdc), (94 << 16) | 73)

    def test_right_bottom_source_edges_and_disabled_windows(self):
        self.layer()
        self.view(0, x=700, y=460, sx=470, sy=950, w=100, h=80)
        for _ in range(3): self.layer()
        self.view(1, x=720)
        self.view(2, visible=0)
        self.view(3, alpha=0)
        self.open(); self.commit()
        self.assertEqual(self.word(self.saved + 0xa0) & 0x1111, 0x1000)
        self.assertEqual(self.word(self.saved + 0xdc), (9 << 16) | 9)

    def test_close_restores_graphics_and_preserves_main_video(self):
        original = bytes((i * 13 + 7) & 255 for i in range(0x98))
        positions = bytes(range(32))
        self.h.write(self.saved + 0x50, original)
        self.h.write(self.input + 0x14, positions)
        self.h.write(self.saved + 2, b'\x94\xa2')
        self.h.write(self.saved + 8, b'\xb6\xc3')
        self.h.write(self.input + 0x3c, struct.pack('<I', 0x76543210))
        self.layer(); self.view(0); self.open(); self.commit()
        self.assertNotEqual(self.h.read(self.saved + 0x50, 0x98), original)
        # A guest-owned video update while the graphics session is active.
        self.h.write(self.saved + 0x3c, struct.pack('<I', 0x12345678))
        self.h.write(self.input + 0xc, struct.pack('<I', 0x11223344))
        self.call('x70_compositor_close')
        self.assertEqual(self.call('x70_compositor_state'), 3)
        self.commit()
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.assertEqual(self.h.read(self.saved + 0x50, 0x98), original)
        self.assertEqual(self.h.read(self.input + 0x14, 32), positions)
        self.assertEqual(self.h.read(self.saved + 2, 2), b'\x94\xa2')
        self.assertEqual(self.h.read(self.saved + 8, 2), b'\xb6\xc3')
        self.assertEqual(self.word(self.input + 0x3c), 0x76543210)
        self.assertEqual(self.word(self.saved + 0x3c), 0x12345678)
        self.assertEqual(self.word(self.input + 0xc), 0x11223344)
        self.assertEqual(self.redraws, [2])
        self.assertEqual(self.order[-2:], ['apply', 'redraw'])
        self.call('x70_compositor_close'); self.commit()
        self.assertEqual(self.redraws, [2])
        self.call('x70_compositor_stock_render')
        self.assertEqual(self.renders, [1])

    def test_cancel_open_before_commit_does_not_restore_unowned_state(self):
        original = bytes(range(0x98))
        self.h.write(self.saved + 0x50, original)
        self.open(); self.call('x70_compositor_close'); self.commit()
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.assertEqual(self.h.read(self.saved + 0x50, 0x98), original)
        self.assertEqual(self.redraws, [])
        self.assertEqual(self.applied, [], 'unacquired close requested a new plane write')
        self.call('x70_compositor_close'); self.commit()
        self.assertEqual(self.h.read(self.saved + 0x50, 0x98), original)

    def test_close_without_timing_callback_completes_on_task_poll(self):
        # An output whose timing event never arrives must not leave stock OSD
        # suppressed: the unacquired session closes when its subscription is removed.
        self.layer(); self.view(0); self.open()
        self.call('x70_compositor_close')
        self.call('x70_compositor_stock_render')
        self.assertEqual(self.renders, [])
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.assertEqual(self.cancellations, [321])
        self.assertEqual(self.redraws, [])
        self.call('x70_compositor_stock_render')
        self.assertEqual(self.renders, [1])
        self.commit()
        self.assertEqual(self.applied, [], 'late callback published after close')

    def test_close_redraw_waits_for_task_poll(self):
        self.layer(); self.view(0); self.open(); self.commit()
        self.call('x70_compositor_close'); self.commit()
        self.assertEqual(self.redraws, [], 'LCD commit posted a UI queue message')
        for mode in (0xd1, 0xd2):
            result = self.h.call(self.symbols['x70_compositor_state'], cpsr=mode)
            self.results.append(result)
            self.assertTrue(result['returned'], result.get('failure'))
            self.assertEqual(result['return_value'], 0)
            self.assertEqual(self.redraws, [], 'Interrupt-mode query consumed pending redraw')
        # Stock interrupt trampolines may switch into SVC mode; nesting also
        # has to clear before a query is allowed to send to the UI queue.
        nesting = self.symbols['kernel0_interrupt_nesting']
        self.h.write(nesting, struct.pack('<I', 1))
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.assertEqual(self.redraws, [])
        self.h.write(nesting, bytes(4))
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.assertEqual(self.redraws, [2])
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.assertEqual(self.redraws, [2])
        # Stock redraws by itself when it changes the output: the close owes nothing.
        self.call('x70_compositor_withhold_redraw', 1)
        self.open(); self.commit(); self.call('x70_compositor_close'); self.commit()
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.call('x70_compositor_withhold_redraw', 0)
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.assertEqual(self.redraws, [2])

    def test_frame_clock_and_callback_close_and_renderer_waiters(self):
        self.layer(); self.layer()
        self.open(self.symbols['compositor_test_frame'])
        waiters = self.symbols['render_state'] + 0x118
        self.h.write(waiters, struct.pack('<I', self.symbols['compositor_test_waiter']))
        self.call('x70_compositor_stock_render')
        self.assertEqual(self.renders, [])
        self.assertEqual(self.word(waiters), 0)
        self.assertEqual(self.word(self.symbols['compositor_test_waiters']), 1)
        self.commit()
        self.assertEqual(self.word(self.symbols['compositor_test_time']), 1234)
        self.assertEqual(self.word(self.symbols['compositor_test_frames']), 1)
        self.assertEqual(self.layer(), 0xffffffff)  # active external mutation refuses
        self.assertEqual(self.view(0), 0xffffffff)
        self.h.replace_payload(self.symbols['compositor_test_close_frame'], struct.pack('<I', 2),
                               reason='test client requests close on its second callback')
        self.commit()
        self.assertEqual(self.call('x70_compositor_state'), 0)
        self.commit()
        self.assertEqual(self.word(self.symbols['compositor_test_frames']), 2)
        self.assertEqual(self.redraws, [2])

    def test_stock_output_hold_releases_at_limit_on_next_publish(self):
        # MENU arms the hold before any GL publication. Stock publications to the
        # output engine are withheld until the limit; the first publish after it
        # goes through, and the hold stays released.
        self.elapsed_ms = 0
        self.call('x70_compositor_hold_stock_output', 80)
        self.call('x70_compositor_apply_saved', 1)
        self.assertEqual(self.stock_applies, [], 'output engine published during the hold')
        self.elapsed_ms = 79
        self.call('x70_compositor_apply_saved', 1)
        self.assertEqual(self.stock_applies, [], 'hold ended before its limit')
        self.call('x70_compositor_apply_saved', 0)
        self.assertEqual(self.stock_applies, [0], 'hold must not withhold the other engine')
        self.elapsed_ms = 80
        self.call('x70_compositor_apply_saved', 1)
        self.assertEqual(self.stock_applies, [0, 1], 'limit did not release the hold')
        self.elapsed_ms = 0
        self.call('x70_compositor_apply_saved', 1)
        self.assertEqual(self.stock_applies, [0, 1, 1], 'released hold withheld again')

    def test_close_releases_stock_output_hold(self):
        self.elapsed_ms = 0
        self.call('x70_compositor_hold_stock_output', 80)
        self.call('x70_compositor_apply_saved', 1)
        self.assertEqual(self.stock_applies, [], 'output engine published during the hold')
        self.call('x70_compositor_close')
        self.call('x70_compositor_apply_saved', 1)
        self.assertEqual(self.stock_applies, [1], 'close did not release the hold before its limit')

    def test_validation_and_slot_reuse(self):
        pointer = self.symbols['compositor_test_pixels']
        for args in ((0, 2048, 480, 960), (pointer & 0x3fffffff, 2048, 480, 960),
                     (pointer + 1, 2048, 480, 960), (pointer, 2047, 480, 960),
                     (pointer, 2048, 513, 960), (pointer, 16388, 480, 960),
                     (0x5ffffffc, 2048, 480, 960), (pointer, 2048, 480, 0)):
            self.assertEqual(self.call('x70_compositor_layer_create', *args), 0xffffffff)
        self.assertEqual(self.layer(), 0)
        for kwargs in (dict(x=-32769), dict(sy=32768), dict(alpha=129), dict(w=0), dict(visible=2)):
            self.assertEqual(self.view(0, **kwargs), 0xffffffff)
        self.assertEqual(self.call('x70_compositor_layer_destroy', -1), 0xffffffff)
        self.assertEqual(self.call('x70_compositor_layer_destroy', 0), 0)
        self.assertEqual(self.layer(), 0)
        self.assertEqual(self.call('x70_compositor_open', 0, 480, 0, 0), 0xffffffff)
        self.assertEqual(self.call('x70_compositor_open', 721, 480, 0, 0), 0xffffffff)
        self.open()
        self.assertEqual(self.call('x70_compositor_open', 720, 480, 0, 0), 0xffffffff)

    # struct compositor: nine base words, three snapshot words, six callback
    # and context words, then layers[0].buffer.
    layer_offset = 72

    def test_layer_contents_swaps_storage_with_the_same_geometry(self):
        pixels, header = self.symbols['compositor_test_pixels'], self.symbols['compositor_test_header']
        self.assertEqual(self.layer(), 0)
        for layer, buffer in ((0, header + 2), (0, header & 0x3fffffff), (0, 0x5ffffffc), (-1, header), (7, header)):
            self.assertEqual(self.call('x70_compositor_layer_contents', layer, buffer), 0xffffffff)
        self.assertEqual(self.call('x70_compositor_layer_contents', 0, header), 0)
        self.assertEqual(self.word(self.symbols['compositor'] + self.layer_offset), header)
        self.assertEqual(self.call('x70_compositor_layer_contents', 0, pixels), 0)
        self.assertEqual(self.word(self.symbols['compositor'] + self.layer_offset), pixels)


if __name__ == '__main__':
    unittest.main(verbosity=2)
