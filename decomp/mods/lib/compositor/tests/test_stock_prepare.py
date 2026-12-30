"""The stock commit preparer observes staged windows before application."""
import struct
import unittest

from decomp.mods.lib.compositor.tests import test_compositor as base


class StockPrepareTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build, cls.manifest, cls.symbols = base.build_client()

    setUp = base.CompositorTests.setUp
    call = base.CompositorTests.call
    word = base.CompositorTests.word
    open = base.CompositorTests.open

    def tearDown(self):
        self.h.board.close()

    def test_commit_subscribers_keep_registration_order_and_cannot_replace_each_other(self):
        events = []
        names = ('compositor_test_waiter', 'compositor_test_frame',
                 'compositor_test_start', 'compositor_test_request')
        for index, name in enumerate(names):
            address = self.symbols[name]
            self.h.stub(address, lambda c, i=index: events.append((i, c.arg(0), c.arg(1))) or 0,
                        label='independent output commit subscriber')
            self.assertEqual(self.call('x70_compositor_observe_commit', address), 0)
            self.assertEqual(self.call('x70_compositor_observe_commit', address), 0)
        self.assertEqual(self.call('x70_compositor_observe_commit', 0), 0xffffffea)
        self.assertEqual(self.call('x70_compositor_observe_commit',
                                   self.symbols['compositor_test_change_osd']), 0xffffffe4)
        self.h.write(self.runtime + 0xc, struct.pack('<I', 1))
        self.call('display_apply_saved_engine1')
        self.assertEqual(events, [(i, 1, 1) for i in range(4)])
        self.assertEqual(self.stock_applies, [1])

    def test_single_owner_preparer_runs_between_staging_and_stock_apply(self):
        symbols = self.symbols
        prepare = symbols['compositor_test_waiter']
        post = symbols['compositor_test_frame']
        self.assertEqual(self.call('x70_compositor_register_stock_prepare', 0), 0xffffffea)
        self.assertEqual(self.call('x70_compositor_register_stock_prepare', prepare), 0)
        self.assertEqual(self.call('x70_compositor_register_stock_prepare', prepare), 0)
        self.assertEqual(self.call('x70_compositor_register_stock_prepare', post), 0xffffffe4)

        events = []
        saved = symbols['display_saved_bank'] + 0x1a4
        packet = struct.pack('<4I', 0x22000c, 0x400030, 0x01234000, 0x55)

        def preparing(c):
            stock_window = c.arg(1)
            events.append(('prepare', c.arg(0), stock_window,
                           self.h.read(saved + 0xa8 + stock_window * 16, 16)))
            return 0

        def applying(c):
            events.append(('apply', c.arg(0)))
            return 0

        def observing(c):
            events.append(('post', c.arg(0), c.arg(1)))
            return 0

        self.h.stub(prepare, preparing, label='pre-apply stock-window preparation callback')
        self.h.stub(post, observing, label='existing post-commit observer remains independent')
        self.h.unstub(0x962d54)
        self.h.stub(0x962d54, applying, label='stock apply boundary')
        self.call('x70_compositor_observe_commit', post)

        self.h.write(saved + 0xa8, packet)
        descriptor = self.h.alloc(24, data=struct.pack(
            '<2I2i2I', symbols['compositor_test_pixels'], 2048, 12, 34, 48, 64))
        self.assertEqual(self.call('x70_compositor_present_bitmaps', 1, descriptor, 1), 0)
        self.h.write(self.runtime + 0xc, struct.pack('<I', 1))
        self.call('display_apply_saved_engine1')

        self.assertEqual(events, [
            ('prepare', 1, 3, packet),
            ('apply', 1),
            ('post', 1, 1),
        ])

        # With passive windows withdrawn, the normal stock surface stays in 0.
        events.clear()
        self.assertEqual(self.call('x70_compositor_present_bitmaps', 1, 0, 0), 0)
        self.call('display_apply_saved_engine1')
        self.assertEqual(events, [
            ('prepare', 1, 0, packet),
            ('apply', 1),
            ('post', 1, 1),
        ])

    def test_preparer_is_limited_to_active_normal_stock_commits(self):
        callback = self.symbols['compositor_test_waiter']
        events = []
        self.assertEqual(self.call('x70_compositor_register_stock_prepare', callback), 0)
        self.h.stub(callback, lambda c: events.append((c.arg(0), c.arg(1))) or 0,
                    label='stock preparer calls only on the eligible path')

        # A shadow application with no active processing is not a stock commit.
        self.h.write(self.runtime + 0xc, struct.pack('<I', 0))
        self.call('display_apply_saved_engine1')
        self.assertEqual(events, [])

        # Alternate-source output bypasses the normal stock presentation path.
        self.h.write(self.runtime + 0xc, struct.pack('<I', 1))
        self.h.write(self.symbols['display_context_selection'], b'\1')
        self.call('display_apply_saved_engine1')
        self.assertEqual(events, [])

        # A stock capture owns the render path even though the compositor is closed.
        self.h.write(self.symbols['display_context_selection'], b'\0')
        self.call('x70_compositor_capture_stock', callback, 0)
        self.call('display_apply_saved_engine1')
        self.assertEqual(events, [])
        self.call('x70_compositor_capture_stock', 0, 0)

        # A non-closed compositor session also owns the output path.
        self.open()
        self.call('display_apply_saved_engine1')
        self.assertEqual(events, [])


if __name__ == '__main__':
    unittest.main()
