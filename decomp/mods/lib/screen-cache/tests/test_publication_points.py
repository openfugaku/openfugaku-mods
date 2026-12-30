"""Publication probes follow the selected image's checked wrapper symbols."""
import importlib.util
from pathlib import Path
import struct
import unittest
import numpy as np

WALKTHROUGH = Path(__file__).resolve().parents[1] / 'walkthroughs' / 'windows.py'
SPEC = importlib.util.spec_from_file_location('screen_cache_windows', WALKTHROUGH)
windows = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(windows)


class FakeBoard:
    def __init__(self, words=None, caches=None):
        self.words = words
        self.caches = caches or {}
        self.reads = []

    def read_memory(self, address, size, _alias):
        self.reads.append((address, size))
        if size == 60:
            return struct.pack('<15I', *self.caches[address])
        return struct.pack('<I', self.words[address])


class FakeCamera:
    def __init__(self, symbols, words=None, caches=None):
        self.symbols = symbols
        self.board = FakeBoard(words, caches)


class FakeFrame:
    def __init__(self, rgb, sources=()):
        self.rgb = rgb
        self.state = {'graphics': [{'source': hex(source)} for source in sources]}


class PublicationPointTests(unittest.TestCase):
    def test_points_follow_selected_wrapper_entries(self):
        symbols = {
            'display_apply_saved_engine0': 0x00123400,
            'display_apply_saved_engine1': 0x00234500,
        }
        points = {
            symbols['display_apply_saved_engine0'] + 0x10: windows.PUBLICATION_RETURN_WORD,
            symbols['display_apply_saved_engine1'] + 0x10: windows.PUBLICATION_RETURN_WORD,
        }
        camera = FakeCamera(symbols, points)

        self.assertEqual(windows.publication_points(camera), {
            0x00123410: 0,
            0x00234510: 1,
        })
        self.assertEqual(camera.board.reads, [(0x00123410, 4), (0x00234510, 4)])

    def test_changed_return_instruction_is_rejected(self):
        camera = FakeCamera({
            'display_apply_saved_engine0': 0x00123400,
            'display_apply_saved_engine1': 0x00234500,
        }, {
            0x00123410: windows.PUBLICATION_RETURN_WORD,
            0x00234510: 0xe12fff1e,
        })

        with self.assertRaisesRegex(AssertionError, 'not the checked wrapper return'):
            windows.publication_points(camera)


class PublicationModeTests(unittest.TestCase):
    def setUp(self):
        self.symbols = {'note_shown_cache': 0x1000, 'note_kept_cache': 0x2000}
        self.frame = FakeFrame(np.full((2, 2, 3), 255, dtype=np.uint8), sources=(0x9000,))
        self.mask = (np.array([[0, 0], [0, 1], [1, 0], [1, 1]]),
                     np.full((4, 3), 255, dtype=np.uint8))

    def camera(self, footer_source, live_source=0):
        footer = [0] * 15
        footer[1], footer[6] = 1, footer_source
        live = [0] * 15
        live[1], live[6] = 1, live_source
        return FakeCamera(self.symbols, caches={0x1000: footer, 0x2000: live})

    def test_copy_checks_composed_pixels_without_a_cache_source_plane(self):
        camera = self.camera(0x8000)

        fractions = windows._visible_identity_candidates(
            camera, self.frame, windows.SCREEN_CACHE_COPY,
            {False: self.mask, True: self.mask})

        self.assertEqual(fractions, [1.0, 1.0])

    def test_compositor_still_requires_the_cache_source_plane(self):
        camera = self.camera(0x8000)
        masks = {False: self.mask, True: self.mask}
        self.assertEqual(windows._visible_identity_candidates(
            camera, self.frame, windows.SCREEN_CACHE_COMPOSITOR, masks), [])

        camera = self.camera(0x9000, 0x9000)
        self.assertEqual(windows._visible_identity_candidates(
            camera, self.frame, windows.SCREEN_CACHE_COMPOSITOR, masks), [1.0, 1.0])

    def test_retained_copy_cache_checks_pixels_without_source_plane(self):
        points = np.array([[0, 0], [0, 1], [1, 0], [1, 1]])
        expected = np.full((4, 3), 255, dtype=np.uint8)
        frame = FakeFrame(np.full((2, 2, 3), 255, dtype=np.uint8), sources=(0x9000,))

        self.assertEqual(windows._retained_fraction(
            frame, windows.SCREEN_CACHE_COPY, 0x8000, points[:, 0], points[:, 1],
            expected, 'indicator'), 1.0)

        hidden = FakeFrame(np.zeros((2, 2, 3), dtype=np.uint8), sources=(0x9000,))
        self.assertEqual(windows._retained_fraction(
            hidden, windows.SCREEN_CACHE_COPY, 0x8000, points[:, 0], points[:, 1],
            expected, 'indicator'), 0.0)

    def test_retained_compositor_cache_keeps_source_presence_check(self):
        points = np.array([[0, 0], [0, 1], [1, 0], [1, 1]])
        expected = np.full((4, 3), 255, dtype=np.uint8)
        with self.assertRaisesRegex(AssertionError, 'retained window absent'):
            windows._retained_fraction(
                self.frame, windows.SCREEN_CACHE_COMPOSITOR, 0x8000,
                points[:, 0], points[:, 1], expected, 'indicator')

        frame = FakeFrame(np.full((2, 2, 3), 255, dtype=np.uint8), sources=(0x8000,))
        self.assertEqual(windows._retained_fraction(
            frame, windows.SCREEN_CACHE_COMPOSITOR, 0x8000,
            points[:, 0], points[:, 1], expected, 'indicator'), 1.0)

    def test_copy_hidden_requires_identity_pixels_to_be_absent(self):
        camera = self.camera(0x8000)
        masks = {False: self.mask, True: self.mask}
        with self.assertRaisesRegex(AssertionError, 'pixels remain'):
            windows._assert_identity_hidden(
                camera, self.frame, windows.SCREEN_CACHE_COPY, masks, 'playback')

        empty = FakeFrame(np.zeros((2, 2, 3), dtype=np.uint8), sources=(0x9000,))
        windows._assert_identity_hidden(
            camera, empty, windows.SCREEN_CACHE_COPY, masks, 'playback')

    def test_compositor_hidden_keeps_source_absence_check(self):
        camera = self.camera(0x9000)
        with self.assertRaisesRegex(AssertionError, 'covers playback'):
            windows._assert_identity_hidden(
                camera, self.frame, windows.SCREEN_CACHE_COMPOSITOR,
                {False: self.mask, True: self.mask}, 'playback')

        camera = self.camera(0x8000)
        windows._assert_identity_hidden(
            camera, self.frame, windows.SCREEN_CACHE_COMPOSITOR,
            {False: self.mask, True: self.mask}, 'playback')


if __name__ == '__main__':
    unittest.main()
