"""Follow's downstream oracle requires scene pixels and the full LCD mirror."""
from pathlib import Path
from contextlib import contextmanager
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import numpy as np
from fujimod.walkthroughs import discover


class HDMIOutputOracleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        guides = discover(Path(__file__).parent)
        cls.module = __import__(next(g for g in guides if g.source.stem == 'output').function.__module__, fromlist=['_hdmi_frame'])
        cls.hero = staticmethod(next(g.function for g in guides if g.source.stem == 'hero'))

    def setUp(self):
        video = {0: 1, 0x2c: 0x20000}
        self.registers = patch.object(self.module, 'register_banks', return_value=(video, dict(video)))
        self.registers.start()
        self.addCleanup(self.registers.stop)

    def camera(self, av=0):
        symbols = dict(hdmi_rec_enabled=0x1000, hdmi_rec_follow_log=0x2000,
                       operation_preview_state=0x3000, display_configuration_selection=0x4000,
                       hdmi_runtime=0x5000)
        values = {0x1000:1,0x2010:1,0x2004:10,0x301c:4,0x405c:0x30b3,0x402c:av,0x5014:7,0x5030:2}
        return SimpleNamespace(symbols=symbols,word=lambda address:values.get(address,0),
            session=SimpleNamespace(state_reader=lambda board: {'ui': {'busy': False, 'pending': False}}),
            board=object(), wait_until=lambda predicate, description:self.assertTrue(predicate()))

    def test_hero_records_native_hdmi_before_and_after_shutter_input(self):
        events = []
        @contextmanager
        def display_output(output):
            self.assertEqual(output, 'hdmi')
            events.append('show')
            yield
            events.append('hide')
        @contextmanager
        def step(title, **options):
            events.append(title)
            yield
        camera = SimpleNamespace(symbols=dict(hdmi_rec_settings=0x1000,hdmi_rec_enabled=0x2000),
            word=lambda address:0 if address==0x103c else 1,
            wait_until=lambda predicate, description:self.assertTrue(predicate()),
            connect_hdmi=lambda:events.append('connect'), display_output=display_output,
            half_press_shutter=lambda:events.append('shutter'), check_hdmi=lambda *, live:events.append(('verify', live)))
        self.hero(camera, SimpleNamespace(step=step))
        self.assertEqual(events, ['connect','show','Shooting view on the HDMI monitor',
            ('verify', True),'Half-press the shutter','shutter',('verify', True),'hide'])

    def test_graphics_only_hdmi_frame_cannot_qualify_live_view(self):
        rgb = np.zeros((480,720,3),dtype=np.uint8); rgb[200:250,200:250]=255
        frame=SimpleNamespace(rgb=rgb,png=b'not-published',state=dict(width=720,height=480,graphics=[{'source':'0x1000'}]))
        with patch.object(self.module,'_byte',side_effect=[7,2]),patch.object(self.module,'_frame',return_value=frame):
            with self.assertRaisesRegex(AssertionError,'actual live-view video plane'):
                self.module._hdmi_frame(self.camera(),SimpleNamespace(report={}),live=True)

    def test_different_lcd_composite_cannot_qualify_follow(self):
        hdmi=SimpleNamespace(rgb=np.zeros((480,720,3),dtype=np.uint8),state=dict(width=720,height=480))
        lcd=SimpleNamespace(rgb=np.full((480,720,3),255,dtype=np.uint8))
        with patch.object(self.module,'_byte',side_effect=[7,2]),patch.object(self.module,'_frame',side_effect=[hdmi,lcd]):
            with self.assertRaisesRegex(AssertionError,'LCD composite'):
                self.module._hdmi_frame(self.camera(),SimpleNamespace(report={}),live=True)

    def test_stock_av_switch_cannot_qualify_follow(self):
        with patch.object(self.module,'_frame') as sample:
            with self.assertRaises(AssertionError):
                self.module._hdmi_frame(self.camera(av=1),SimpleNamespace(report={}),live=True)
            sample.assert_not_called()


if __name__=='__main__': unittest.main()
