"""Readiness-oracle regression tests; native scanout is covered by the guides."""
from io import BytesIO
from pathlib import Path
from types import SimpleNamespace
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import numpy as np
from PIL import Image
from fujimod.recording import Frame
from fujimod.walkthroughs import discover


class PanelTests(unittest.TestCase):
    def setUp(self):
        output=TemporaryDirectory()
        self.addCleanup(output.cleanup)
        function = next(item.function for item in discover(Path(__file__).parent)
                        if item.name == 'capture')
        self.wait_for_panel = function.__globals__['wait_for_panel']
        self.reference_patch=patch.dict(self.wait_for_panel.__globals__,{'panel_reference':lambda read,symbols,disable:self.panel[:,:,[3,2,1]],
            'qr_reference':lambda read,symbols:np.full((480,480,3),255,dtype=np.uint8)})
        self.reference_patch.start();self.addCleanup(self.reference_patch.stop)
        self.panel = np.zeros((408, 240, 4), dtype=np.uint8)
        self.panel[:, :, 0] = 255
        for y in (0, 96, 126):
            self.panel[y:y+4, 20:24] = 255
        self.panel[402:407, 20:40] = 255
        self.url = 'https://fujimod.com/bug#?report=test'
        self.captures = 0
        self.board = SimpleNamespace(virtual_ticks=0, read_memory=self.read_memory)
        self.camera = SimpleNamespace(board=self.board,
            output=Path(output.name),
            symbols={},
            word=lambda name: 1 if name == 'report_url' else 0, advance=self.advance)

    def read_memory(self, address, size, core):
        if address == 1:
            return self.url.encode() + b'\0'
        raise AssertionError('Panel readiness must not read a guest pixel buffer')

    def advance(self, ticks):
        self.board.virtual_ticks += 3*12_000_000

    def capture(self, *, corrupt=False):
        self.captures += 1
        pixels = np.zeros((480, 720, 3), dtype=np.uint8)
        pixels[:, 240:] = 255
        pixels[24:432, :240] = self.panel[:, :, [3, 2, 1]]
        pixels[432:434, 20:60] = 255
        if corrupt:
            pixels[300, 200] = 255  # Outside the text/QR/footer checks.
        self.frame = Frame.rgb(720, 480, pixels.tobytes())
        return self.frame

    def test_complete_native_publication_matches_the_reference(self):
        with patch.dict(self.wait_for_panel.__globals__, {
                'zxingcpp': SimpleNamespace(read_barcode=lambda image:
                    SimpleNamespace(text=self.url))}):
            frame = self.wait_for_panel(self.camera, self.capture)
        self.assertEqual(self.captures, 1)
        self.assertIs(frame, self.frame)
        self.assertEqual(Image.open(BytesIO(frame.png())).size, (720, 480))

    def test_extra_panel_pixels_still_fail_the_complete_comparison(self):
        with patch.dict(self.wait_for_panel.__globals__, {
                'zxingcpp': SimpleNamespace(read_barcode=lambda image:
                    SimpleNamespace(text=self.url))}):
            with self.assertRaisesRegex(AssertionError, 'Incomplete report screen'):
                self.wait_for_panel(self.camera, lambda: self.capture(corrupt=True))
        self.assertTrue((self.camera.output/'report-panel-actual.png').is_file())
        self.assertTrue((self.camera.output/'report-panel-expected.png').is_file())




class ShortcutPersistenceTests(unittest.TestCase):
    def test_busy_card_waits_for_the_expected_persisted_value(self):
        from tools.emulator.prepare.card import CardBusy
        function = next(item.function for item in discover(Path(__file__).parent)
                        if item.name == 'capture')
        saved = function.__globals__['saved_shortcut']
        from unittest.mock import Mock
        card = SimpleNamespace(read=Mock(side_effect=[
            CardBusy('Virtual SD transfer is in progress'),
            b'{"bug_report":{"shortcut":false}}',
            b'{"bug_report":{"shortcut":false}}',
            b'{"bug_report":{"shortcut":true}}']))
        with patch.object(saved.__globals__['CardFiles'], 'for_board', return_value=card):
            camera = SimpleNamespace(board=object())
            self.assertFalse(saved(camera, False))
            self.assertTrue(saved(camera, False))
            self.assertFalse(saved(camera, True))
            self.assertTrue(saved(camera, True))


if __name__ == '__main__':
    unittest.main()
