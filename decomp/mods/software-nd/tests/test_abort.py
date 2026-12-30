"""Abort waits for native ownership and settings completion before rearming."""
import ctypes as c
import unittest

from decomp.mods.software_nd.tests.software_nd_host import load_library


class Input(c.Structure):
    _fields_ = [(n, c.c_uint) for n in (
        'page', 'ui_idle', 'native_phase', 'objects', 'views', 'processing',
        'retained', 'processed_ready', 'capture_tokens')] + [('restore_ready', c.c_int)]


class Abort(c.Structure):
    _fields_ = [('phase', c.c_uint), ('pending', c.c_uint), ('views', c.c_uint),
                ('reason', c.c_int), ('error', c.c_int)]


class AbortTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_library('abort')
        cls.lib.software_nd_abort_begin.argtypes = [c.POINTER(Abort), c.c_int]
        cls.lib.software_nd_abort_poll.argtypes = [c.POINTER(Abort), c.POINTER(Input)]
        cls.lib.software_nd_abort_result.argtypes = [c.POINTER(Abort), c.c_uint, c.c_int]

    def setUp(self):
        self.s = Abort()
        self.i = Input(page=0x4a, ui_idle=1, restore_ready=1)
        self.assertEqual(self.lib.software_nd_abort_begin(self.s, -125), 0)

    def poll(self):
        return self.lib.software_nd_abort_poll(self.s, self.i)

    def ack(self, action, status=0):
        return self.lib.software_nd_abort_result(self.s, action, status)

    def release(self):
        self.assertEqual(self.poll(), 1)
        self.assertEqual(self.poll(), 0)
        self.assertEqual(self.ack(1), 0)

    def finish(self):
        self.assertEqual(self.poll(), 4)
        self.assertEqual(self.ack(4), 0)
        self.i.restore_ready = 0
        self.assertEqual(self.poll(), 0)
        self.i.restore_ready = 1
        self.assertEqual(self.poll(), 5)
        self.assertEqual((self.s.phase, self.s.reason), (5, -125))
        self.assertEqual(self.poll(), 0)

    def test_first_review_retake_waits_for_processing_and_actual_view_completion(self):
        self.release()
        self.i.page, self.i.native_phase, self.i.objects = 0xa4, 4, 1
        self.assertEqual(self.poll(), 0)
        self.i.processed_ready = 1
        self.assertEqual(self.poll(), 2)
        self.ack(2)
        self.i.page = 0x4a
        self.assertEqual(self.poll(), 0)
        self.i.views += 1
        self.i.native_phase, self.i.objects = 0, 0
        self.finish()

    def test_second_retake_then_discard_then_tokens_then_free(self):
        self.release()
        self.i.page, self.i.native_phase, self.i.objects = 0xa4, 4, 2
        self.i.processed_ready = 1
        self.assertEqual(self.poll(), 2)
        self.ack(2)
        self.i.views += 1
        self.i.page, self.i.native_phase = 0x4a, 8
        self.assertEqual(self.poll(), 3)
        self.ack(3)
        self.i.native_phase, self.i.objects, self.i.capture_tokens = 9, 0, 1
        self.assertEqual(self.poll(), 0)
        self.i.capture_tokens = 0
        self.finish()

    def test_live_or_retained_dma_never_releases_planes(self):
        self.release()
        self.i.native_phase, self.i.objects = 8, 1
        self.i.processing = 1
        self.assertEqual(self.poll(), 0)
        self.i.processing, self.i.retained = 0, 1
        for _ in range(20):
            self.assertEqual(self.poll(), 0)
        self.i.retained = 0
        self.assertEqual(self.poll(), 3)

    def test_failed_discard_preserves_ownership_and_original_reason(self):
        self.release()
        self.i.native_phase, self.i.objects = 8, 1
        self.assertEqual(self.poll(), 3)
        self.assertEqual(self.ack(3, -16), -16)
        self.assertEqual(self.poll(), -16)
        self.assertEqual(self.s.reason, -125)
        self.assertEqual(self.lib.software_nd_abort_begin(self.s, -5), -16)

    def test_unknown_native_phase_or_pending_ui_never_frees(self):
        self.release()
        self.i.native_phase = 7
        self.assertEqual(self.poll(), 0)
        self.i.native_phase, self.i.ui_idle = 0, 0
        self.assertEqual(self.poll(), 0)
        self.i.ui_idle, self.i.page = 1, 0xef
        self.assertEqual(self.poll(), 0)

    def test_wrong_command_result_cannot_release_wait(self):
        self.assertEqual(self.poll(), 1)
        self.assertEqual(self.ack(4), -22)
        self.assertEqual(self.poll(), 0)
        self.assertEqual(self.ack(1, -5), -5)
        self.assertEqual(self.poll(), -5)

    def test_restore_failure_is_not_completion_and_done_can_restart(self):
        self.release()
        self.assertEqual(self.poll(), 4)
        self.ack(4)
        self.i.restore_ready = -5
        self.assertEqual(self.poll(), -5)
        self.setUp()
        self.release()
        self.finish()
        self.assertEqual(self.lib.software_nd_abort_begin(self.s, -61), 0)
        self.assertEqual(self.s.reason, -61)


if __name__ == '__main__':
    unittest.main()
