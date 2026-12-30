"""Compiled orchestration with explicit DMA-boundary stubs and real ARM fitting.

Raw point fixtures certify ordering, rejection and ownership only. These tests
do not claim that the stubbed engines detected, reduced or warped any pixels.
"""
import ctypes as c
from importlib import import_module
import struct
import unittest

native = import_module('decomp.mods.lib.image-registration.x70-110.tests.test_native_requests')
reduction = import_module('decomp.mods.lib.image-registration.x70-110.tests.test_reduction')
policy = import_module('decomp.mods.lib.image-registration.x70-110.tests.test_stack_policy')
warp = import_module('decomp.mods.lib.image-registration.x70-110.tests.test_warp')

U = native.U


class Request(c.Structure):
    _fields_ = [('generation', U), ('reference', native.Raster), ('frame', native.Raster),
                ('output', native.Raster), ('detection', native.stock.DetectionOptions),
                ('matching', native.stock.MatchingOptions), ('first', reduction.Options),
                ('later', reduction.Options), ('affine', c.c_ubyte * 48),
                ('policy', policy.Policy), ('workspace', U), ('wait', U), ('context', U)]


class Report(c.Structure):
    _fields_ = [(name, U) for name in ('generation', 'phase', 'retained', 'operation')] + [
        ('status', c.c_int), ('cancel_status', c.c_int), ('quality', policy.Quality), ('fit', warp.Fit)]


class Stack(unittest.TestCase):
    setUpClass = classmethod(native.NativeRequests.setUpClass.__func__)
    call = native.NativeRequests.call
    upload = native.NativeRequests.upload
    words = native.NativeRequests.words
    tearDown = native.NativeRequests.tearDown

    def setUp(self):
        native.NativeRequests.setUp(self)
        self.workspace = self.h.alloc(39936, align=128)
        coordinates = [(96 + x * 32, 64 + y * 22) for y in range(16) for x in range(16)]
        raw = b''.join(struct.pack('<2I', policy.point(x, y), 0) for x, y in coordinates)
        self.h.write(self.workspace, raw)
        self.h.write(self.workspace + 4096, raw)
        self.r = Request()
        self.r.generation = 17
        for image, address in ((self.r.reference, 0x04000000), (self.r.frame, 0x05000000),
                               (self.r.output, 0x06000000)):
            image.storage = native.stock.Buffer(address, 1280 * 480)
            image.pitch = image.row_bytes = 1280
            image.rows, image.flags = 480, 0x100000
        self.r.detection = native.stock.DetectionOptions(
            16, 16, 32, 32, 24, 24, 32, 24, 2, 2, 64, 64, 0,
            (U * 3)(1, 8, 14), (U * 2)(256, 20))
        self.r.matching = native.stock.matching().options
        self.r.policy = policy.Policy(32, 16, 85, 6, 50, 32)
        self.r.workspace, self.r.wait = self.workspace, self.symbols['stock_registration_stack_wait']
        options = self.h.alloc(48)
        self.call('stock_registration_options', options)
        self.r.affine[:] = self.h.read(options, 48)
        self.report_address = self.h.alloc(c.sizeof(Report), data=bytes(c.sizeof(Report)))
        self.fail_start, self.fail_poll, self.cancel_error = None, None, 0
        self.pending = False
        self.warp = None
        for name, kind in (('native_detection', 'detect'), ('pyramid', 'pyramid'),
                           ('native_matching', 'match'), ('warp', 'warp')):
            def start(context, kind=kind):
                self.events.append('start-' + kind)
                self.current = kind
                if kind == 'warp':
                    self.warp = warp.Request.from_buffer_copy(context.read(context.arg(0), c.sizeof(warp.Request)))
                self.pending = True
                return -5 if kind == self.fail_start else 0
            self.h.stub(self.symbols['x70_registration_start_' + name], start,
                        label='Explicit stack lifecycle stub: start-' + kind + '; no DMA')
        for suffix, kind in (('', 'matching'), ('_pyramid', 'pyramid'), ('_warp', 'warp')):
            def poll(context, kind=kind):
                self.events.append('poll-' + kind)
                if self.current == self.fail_poll:
                    return -5
                if self.pending:
                    self.pending = False
                    return 1
                return 0
            def cancel(context, kind=kind):
                self.events.append('cancel-' + kind)
                return self.cancel_error
            self.h.stub(self.symbols['x70_registration_poll' + suffix], poll,
                        label='Explicit stack lifecycle stub: completion only; no pixels')
            self.h.stub(self.symbols['x70_registration_cancel' + suffix], cancel,
                        label='Explicit stack lifecycle stub: cancellation fault injection')

    def align(self):
        status = self.call('stock_registration_stack_align', self.upload(self.r), self.report_address)
        return status, Report.from_buffer_copy(self.h.read(self.report_address, c.sizeof(Report)))

    def test_order_real_compaction_fit_and_local_warp_origin(self):
        status, report = self.align()
        self.assertEqual(status, 0)
        self.assertEqual((report.phase, report.retained, report.quality.inliers), (7, 0, 256))
        self.assertEqual([e for e in self.events if e.startswith('start-')],
                         ['start-detect', 'start-pyramid', 'start-pyramid', 'start-match', 'start-warp'])
        self.assertFalse(any(e.startswith('cancel-') for e in self.events))
        self.assertEqual(list(report.fit.matrix), [65536, 0, 0, 65536, 0, 0])
        self.assertEqual(list(self.warp.fit.matrix), [65536, 0, 0, 65536, 32 * 65536, 32 * 65536])
        self.assertEqual(self.warp.output.storage.address, 0x06000000 + 32 * 1280 + 64)
        self.assertEqual((self.warp.output.row_bytes, self.warp.output.rows), (1152, 416))

    def test_start_and_poll_errors_cancel_the_correct_engine_and_stop(self):
        for stage in ('detect', 'pyramid', 'match', 'warp'):
            for failure in ('start', 'poll'):
                with self.subTest(stage=stage, failure=failure):
                    self.events.clear()
                    self.fail_start = self.fail_poll = None
                    self.h.write(self.report_address, bytes(c.sizeof(Report)))
                    setattr(self, 'fail_' + failure, stage)
                    status, report = self.align()
                    self.assertEqual((status, report.status, report.retained), (-5, -5, 0))
                    owner = 'matching' if stage in ('detect', 'match') else stage
                    self.assertEqual(self.events[-1], 'cancel-' + owner)

    def test_cancellation_failure_retains_every_allocation_until_same_task_drain(self):
        self.fail_poll, self.cancel_error = 'match', -5
        status, report = self.align()
        self.assertEqual((status, report.retained, report.cancel_status), (-5, 1, -5))
        self.assertEqual(self.align()[0], -22)
        self.cancel_error = 0
        self.assertEqual(self.call('stock_registration_stack_drain', self.report_address), 0)
        self.assertEqual(Report.from_buffer_copy(self.h.read(self.report_address, c.sizeof(Report))).retained, 0)

    def test_wait_deadline_cancels_instead_of_manufacturing_completion(self):
        self.r.context = 1
        status, report = self.align()
        self.assertEqual((status, report.retained), (-110, 0))
        self.assertEqual(self.events[-1], 'cancel-matching')
        self.assertNotIn('start-pyramid', self.events)

    def test_rejected_points_never_submit_a_warp(self):
        self.h.write(self.workspace + 4096, b'\xff' * 2048)
        status, report = self.align()
        self.assertEqual((status, report.retained), (-61, 0))
        self.assertNotIn('start-warp', self.events)

    def test_bad_policy_and_aliases_refuse_before_engine_acquisition(self):
        self.r.policy.border = 480
        self.assertEqual(self.align()[0], -22)
        self.assertFalse(self.events)
        self.r.policy.border = 32
        self.r.output = self.r.reference
        self.assertEqual(self.align()[0], -22)
        self.assertFalse(self.events)


if __name__ == '__main__':
    unittest.main()
