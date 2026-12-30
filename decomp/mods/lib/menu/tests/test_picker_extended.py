"""Picker admission through an actual fixture-patched stock bitmap catalog."""
import struct
import unittest
if __package__:
    from . import test_picker as base
else:
    from decomp.mods.lib.menu.tests import test_picker as base


class ExtendedPickerTests(base.PickerTests):
    BUILD_ENV='X70_PICKER_EXTENDED_BUILD'
    BUILD_SOURCES=('picker-probe','picker-extended-probe')

    def test_extended_id_is_resolved_by_stock_getters_and_admitted(self):
        table=self.symbols['picker_fixture_bitmaps']
        width,height,kind,data=struct.unpack('<2H2I',self.h.read(table+11*12,12))
        self.assertGreater(width,0);self.assertGreater(height,0)
        self.assertEqual([self.call(name,0xff000709) for name in
                          ('ov48b_bitmap_width','ov48b_bitmap_height','ov48b_bitmap_kind','ov48b_bitmap_data')],
                         [width,height,kind,data])
        self.assertEqual(self.call('x70_picker_open',self.symbols['extended_picker'],0),0)
        self.assertEqual(self.call('x70_picker_active'),self.symbols['extended_picker'])
        self.scope(1)
        self.assertEqual(self.call('ov48_menu_step_action_five',0),0xff000709)
        self.scope(0)

    def test_unresolvable_id_returns_bitmap_status_and_preserves_inactive_host(self):
        for getter in ('ov48b_bitmap_width','ov48b_bitmap_data'):
            self.assertEqual(self.call(getter,0xff00070a),0)
        self.assertEqual(self.call('x70_picker_bind',self.symbols['unresolved_picker'],
                                   self.symbols['picker_overlay'],0),0xfffffffe)
        self.assertEqual(self.call('x70_picker_open',self.symbols['unresolved_picker'],0),0xfffffffe)
        self.assertEqual(self.call('x70_picker_active'),0)
        self.assertEqual(self.word('picker_events'),0)


if __name__=='__main__':unittest.main()
