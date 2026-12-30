"""Switching CURRENT away with unsaved changes.

The review compares the live settings with CURRENT's file, saves into
CURRENT, and applies the destination only after the card write completes.
Q/Fn previews use their entry snapshot as the source of those changes.
"""
import json
import unittest

from decomp.mods.recipes.tests import test_storage as storage


SHARPNESS = 0x1b0


class LeavingTests(unittest.TestCase):
    fixture = storage.RecipeStorageTests.fixture
    call = storage.RecipeStorageTests.call
    text = storage.RecipeStorageTests.text
    drain = storage.RecipeStorageTests.drain
    status = storage.RecipeStorageTests.status
    catalog = storage.RecipeStorageTests.catalog
    index = storage.RecipeStorageTests.index
    document = storage.RecipeStorageTests.document

    @classmethod
    def setUpClass(cls):
        storage.RecipeStorageTests.setUpClass.__func__(cls)

    def differences_mask(self):
        p = self.f.h.alloc(64, data=bytes(64))
        self.call('recipes_differences', self.a, p)
        return int.from_bytes(self.f.h.read(p, 64), 'little')

    def set_live(self, setting, value):
        raw = self.call('uicom_map_setting_code', setting, value, 3, 1)
        return self.call('ui_profile_setting_write', setting, raw, 0, 7)

    def prepare(self):
        self.fixture(b'{"name":"A","film_simulation":"Velvia","iso":800,"sharpness":0}',
                     extra={'FUJIMOD/CSETTING/B.JSN':
                            b'{"name":"Destination","sharpness":-2}'})
        self.assertEqual(self.call('recipes_reset_changes'), 0)
        self.set_live(SHARPNESS, 4)  # +2 against A's 0
        self.reviews = []
        self.posted = []

        def review(ctx):
            callback = ctx.arg(5)
            self.reviews.append(dict(
                title=ctx.read(ctx.arg(0), 96).split(b'\0')[0].decode(),
                count=ctx.arg(2), initial=ctx.arg(4),
                done=lambda choice: self.f.h.call(callback, (choice,), max_instructions=6_000_000)))
            return 1

        def post(callback):
            self.posted.append(callback.arg(0))
            return 0

        self.f.h.stub(self.symbols['x70_dialog_review'], review,
                      label='Record the CURRENT review and choose its result')
        self.f.h.stub(self.symbols['x70_menu_post'], post,
                      label='Record the review continuation for the test')
        self.protocol_boundaries = set(self.f.h._breakpoints)
        self.a, self.b = self.index('A.JSN'), self.index('B.JSN')

    def open_review(self):
        self.assertEqual(self.call('recipes_select', self.b), 0)
        self.assertEqual(self.drain(), 0)
        self.assertEqual(self.call('recipes_select_finish'), 0)
        self.assertEqual(self.f.get(self.symbols['recipes_leave_state']), 1)
        self.assertEqual(self.call('recipes_current'), self.a)
        self.assertEqual(len(self.reviews), 1)
        review = self.reviews[0]
        self.assertEqual(review['title'], 'Save Changes To A?')
        self.assertEqual(review['initial'], 0)
        self.assertGreaterEqual(review['count'], 1)
        return review

    def finish_pending_work(self):
        """Complete card writes and run every callback the UI is handed."""
        for _ in range(10):
            self.assertEqual(self.drain(), 0)
            if self.posted:
                self.f.h.call(self.posted.pop(0), (), max_instructions=6_000_000)
                continue
            self.assertEqual(self.call('recipes_select_finish'), 0)
            if not self.status()[0]:
                return
        self.fail('Posted CURRENT work did not settle')

    def test_cancel_keeps_current_and_the_file(self):
        self.prepare()
        before = self.document()
        review = self.open_review()
        review['done'](2)
        self.assertEqual(self.f.get(self.symbols['recipes_leave_state']), 0)
        self.assertEqual(self.call('recipes_current'), self.a)
        self.assertEqual(self.document(), before)
        self.assertTrue(self.differences_mask() & (1 << 9))

    def test_discard_applies_the_destination_without_saving(self):
        self.prepare()
        before = self.document()
        review = self.open_review()
        review['done'](1)
        self.finish_pending_work()
        self.assertEqual(self.call('recipes_current'), self.b)
        self.assertEqual(self.document(), before)
        self.assertEqual(self.status()[9], self.b)

    def test_save_writes_current_then_applies_the_destination(self):
        self.prepare()
        review = self.open_review()
        review['done'](0)
        self.assertEqual(self.f.get(self.symbols['recipes_leave_state']), 2)
        self.assertEqual(self.drain(), 0)
        self.assertEqual(self.document()['sharpness'], 2)
        self.assertEqual(self.call('recipes_current'), self.a)
        self.call('recipes_leave_poll')
        self.assertEqual(self.f.get(self.symbols['recipes_leave_state']), 3)
        self.assertEqual(len(self.posted), 1)
        self.finish_pending_work()
        self.assertEqual(self.call('recipes_current'), self.b)
        self.assertEqual(self.status()[9], self.b)
        self.assertEqual(self.document('CSETTING/B.JSN')['sharpness'], -2)

    def test_unchanged_current_switches_without_a_review(self):
        self.prepare()
        self.assertEqual(self.call('recipes_reset_changes'), 0)
        self.assertEqual(self.call('recipes_select', self.b), 0)
        self.finish_pending_work()
        self.assertEqual(self.reviews, [])
        self.assertEqual(self.call('recipes_current'), self.b)

    def test_selecting_the_same_file_does_nothing(self):
        self.prepare()
        self.assertEqual(self.call('recipes_select', self.a), 0)
        self.assertEqual(self.reviews, [])
        self.assertEqual(self.call('recipes_current'), self.a)


if __name__ == '__main__':
    unittest.main()
