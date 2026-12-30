"""Recipe checks use the shared stock RAM frame completion path."""
import unittest

from decomp.mods.recipes.tests import native_settle


class FrameSettleTests(unittest.TestCase):
    def session(self, status='finished-memory-frame'):
        class Session:
            png = b'frame'
            options = None
            samples = 0

            def press(self, name, **options):
                self.options = dict(key=name, **options)
                return dict(navigation=dict(
                    render_settle=dict(status=status,
                        frame_memory=dict(completion='stock-display-wait')),
                    current_menu=dict(pointer=123)))

            def sample(self):
                self.samples += 1
                return dict(navigation=dict(current_menu=dict(pointer=123)))

        return Session()

    def test_recipe_rows_follow_a_completed_stock_memory_frame(self):
        session = self.session()
        state = native_settle.key(session, 'back', 123, lambda: True,
                                  lambda png: png == b'frame')
        self.assertEqual(session.options, {'key': 'back', 'render': True})
        self.assertEqual(session.samples, 1)
        self.assertEqual(state['navigation']['current_menu']['pointer'], 123)

    def test_incomplete_stock_render_still_fails(self):
        session = self.session('budget-exhausted')
        with self.assertRaisesRegex(RuntimeError, 'No completed stock OSD memory frame'):
            native_settle.key(session, 'back', 123, lambda: True)

    def test_wrong_node_or_unready_rows_still_fail(self):
        for expected, rows_ready in ((456, lambda: True), (123, lambda: False)):
            with self.subTest(expected=expected):
                session = self.session()
                with self.assertRaisesRegex(RuntimeError, 'rows did not reach'):
                    native_settle.key(session, 'back', expected, rows_ready)


if __name__ == '__main__':
    unittest.main()
