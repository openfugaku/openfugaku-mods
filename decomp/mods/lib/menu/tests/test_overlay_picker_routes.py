"""Real linked picker routes through the overlay hooks; raster is explicit."""
import struct
import unittest
if __package__:
    from . import test_picker as picker
else:
    from decomp.mods.lib.menu.tests import test_picker as picker


class OverlayPickerRoutes(unittest.TestCase):
    BUILD_ENV = picker.PickerTests.BUILD_ENV
    BUILD_SOURCES = picker.PickerTests.BUILD_SOURCES
    setUpClass = classmethod(picker.PickerTests.setUpClass.__func__)
    setUp = picker.PickerTests.setUp
    call = picker.PickerTests.call
    word = picker.PickerTests.word

    def packet(self, key, phase=0):
        address = self.h.alloc(16, data=struct.pack('<2I2HI', key, 0, phase, 0, 0))
        result = self.call('x70_menu_read_event', address)
        return result, int.from_bytes(self.h.read(address, 4), 'little')

    def clean_scene(self, clean):
        self.h.replace_payload(self.symbols['overlay_rendering_clean'], struct.pack('<I', clean),
            reason='declared UILIB clean-scene scope; real native renderer owns this scope')
        self.call('x70_menu_overlay_scene')

    def test_scene_reference_keeps_picker_linked_and_draws_only_clean_active_host(self):
        draws, stock = [], []
        self.h.stub(self.symbols['ov48_draw_status_panel_01b04024'],
            lambda c: draws.append(1) or 0, label='declared stock picker raster boundary')
        self.h.stub(self.symbols['overlay_draw_selected_setting_preview'],
            lambda c: stock.append(1) or 0, label='declared ordinary stock setting raster boundary')
        self.call('picker_probe', 0)
        self.clean_scene(1)
        self.assertEqual(draws, [1])
        self.assertEqual(stock, [])
        self.clean_scene(0)
        self.assertEqual(stock, [1])
        self.assertEqual(draws, [1])
        self.call('picker_probe', 2)
        self.clean_scene(1)
        self.assertEqual(draws, [1])
        self.assertEqual(stock, [1])

    def test_scene_takeover_claim_skips_only_stock_preview(self):
        draws, stock = [], []
        self.h.stub(self.symbols['ov48_draw_status_panel_01b04024'],
            lambda c: draws.append(1) or 0, label='declared stock picker raster boundary')
        self.h.stub(self.symbols['overlay_draw_selected_setting_preview'],
            lambda c: stock.append(1) or 0, label='declared ordinary stock setting raster boundary')
        self.assertEqual(self.call('picker_probe', 7), 0)
        self.call('picker_probe', 0)

        self.h.replace_payload(self.symbols['picker_takeover_claim_enabled'], struct.pack('<I', 1),
            reason='declared takeover callback claim fixture')
        self.clean_scene(1)
        self.assertEqual(draws, [1])
        self.assertEqual(stock, [])
        self.assertEqual(self.word('picker_takeover_claim_calls'), 1)
        self.assertEqual(self.word('picker_takeover_claim_event'), 0xe3)

        self.clean_scene(0)
        self.assertEqual(draws, [1])
        self.assertEqual(stock, [])
        self.assertEqual(self.word('picker_takeover_claim_calls'), 2)
        self.assertEqual(self.word('picker_takeover_claim_event'), 0xe3)

        self.h.replace_payload(self.symbols['picker_takeover_claim_enabled'], struct.pack('<I', 0),
            reason='declared takeover callback claim fixture')
        self.clean_scene(0)
        self.assertEqual(stock, [1])
        self.assertEqual(self.word('picker_takeover_claim_calls'), 3)
        self.assertEqual(self.word('picker_takeover_claim_event'), 0xe3)

    def test_held_directions_reach_picker_and_do_not_double_post_redraw(self):
        posts = []
        self.h.unstub(0x10dfea4)
        self.h.stub(0x10dfea4, lambda c: posts.append(c.arg(0)) or 0,
            label='declared asynchronous redraw boundary; record real routing requests')
        self.call('picker_probe', 0)
        before = len(posts)
        self.assertEqual(self.packet(3), (1, 3))
        self.assertEqual(len(posts), before + 1)
        self.assertEqual(self.packet(3, 0x40), (1, 3))
        self.assertEqual(self.call('x70_picker_index'), 2)
        self.assertEqual(len(posts), before + 1)
        self.assertEqual(self.packet(3, 0x40), (1, 3))
        self.assertEqual(self.call('x70_picker_index'), 0)
        self.assertEqual(self.word('picker_events'), 4)
        self.assertEqual(len(posts), before + 1)
        self.assertEqual(self.packet(3, 0x80), (1, 3))
        self.assertEqual(self.word('picker_events'), 4)
        self.assertEqual(len(posts), before + 1)

    def test_owned_release_stays_swallowed_after_picker_closes(self):
        self.call('picker_probe', 0)
        self.assertEqual(self.packet(3), (1, 3))
        self.call('picker_probe', 2)
        events = self.word('picker_events')
        self.assertEqual(self.packet(3, 0x40), (1, 3))
        self.assertEqual(self.word('picker_events'), events)
        self.assertEqual(self.packet(3, 0x80), (1, 3))
        self.assertEqual(self.packet(3, 0x80), (0, 3))


if __name__ == '__main__':
    unittest.main(verbosity=2)
