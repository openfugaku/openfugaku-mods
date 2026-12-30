"""Original ARM shutter policy and its verified return splice preserve stock semantics."""
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile
ROOT=Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest
from tools.walkthroughs.inventory import Inventory
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture

class WarningTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        probe=Path(__file__).parent/'warning-probe'
        cls.build=modtest.runtime(probe)
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.s={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        cls.s={**Inventory(cls.build).camera_catalog.stock_symbols(),**cls.s}
        cls.f=NativeFixture(cls.build,max_instructions=100_000_000)
        cls.axis=[0,0,1,3]
        def policy(ctx):
            for index,value in enumerate(cls.axis):cls.f.put(ctx.arg(index),value)
            return 0
        cls.f.h.stub(cls.s['overlay_get_descriptor_axis_policy'],policy,
            label='Declared axis inputs; original policy snapshot, event selection and return splice execute')
        cls.invalid=0
        cls.f.h.stub(cls.s['software_nd_user_capability'],lambda ctx:cls.invalid,
            label='Declared feature capability for render-only policy matrix')
    def color(self,event=13):
        saved={f'r{i}':0x12000000+i for i in range(4,12)}
        result=self.f.call(self.s['overlay_descriptor_primary_adjustment'],(event,),registers=saved)
        for register,value in saved.items():self.assertEqual(self.f.results[-1]['harness']['registers'][register],value)
        snapshot=self.f.h.read(self.s['ov48u_axis_policy_snapshot'],16)
        self.assertEqual(snapshot,struct.pack('<4I',*self.axis))
        return result
    def setUp(self):
        type(self).invalid=0;self.axis[:]=[0,0,1,3]
        self.f.call(self.s['software_nd_warning_probe_selection'],(1,1))
    def test_valid_selected_shutter_keeps_every_stock_color(self):
        for color in (0,1,2,3):
            self.axis[2]=color
            self.assertEqual(self.color(),color)
    def test_invalid_selected_shutter_uses_native_red(self):
        type(self).invalid=-34
        for color in (0,1,2,3):
            self.axis[2]=color
            self.assertEqual(self.color(),2)
    def test_hidden_shutter_and_other_events_remain_hidden(self):
        type(self).invalid=-34;self.axis[0]=2
        self.assertEqual(self.color(),5)
        self.axis[0]=0
        for event in (0,12,14):self.assertEqual(self.color(event),5)
    def test_nominal_composite_duration_uses_original_native_conversion_and_formatting(self):
        self.f.put(self.s['frame_policy']+0xce08,3)
        self.f.put(self.s['menu_cursor']+0x1368,0)
        self.f.put(self.s['ui_input_settings'],0x1f)
        output=self.f.h.alloc(32)
        for step,expected in ((13,'30"'),(22,'4"'),(28,'1"'),(31,'2'),(34,'4'),(47,'60'),(65,'4000')):
            self.f.put(self.s['ui_input_settings']+0xb0,step)
            self.f.h.write(output,bytes(32))
            self.f.call(self.s['FM_StockDisplay_sequenceShutterLabel'],(output,))
            self.assertEqual(self.f.h.read(output,32).split(b'\0')[0].decode(),expected)
    def test_refused_half_press_has_no_restore_generation_and_can_retry(self):
        self.f.put(self.s['ui_input_settings'],0x1f)
        self.f.put(self.s['ui_input_settings']+4,2)
        self.f.put(self.s['ui_input_settings']+8,0)
        self.f.h.stub(self.s['software_nd_begin'],0,label='Declared successful allocation admission; no capture or DMA')
        self.f.h.stub(self.s['ui_rec_s1_candidate'],0,label='Declared native S1 sink; admission logic executes')
        status=[-34]
        self.f.h.stub(self.s['software_nd_select_exposure'],lambda ctx:status[0],label='Declared invalid then valid constituent shutter')
        state=self.s['software_nd_arming']
        self.f.call(self.s['FM_ShootingRequests_halfPress'])
        self.assertEqual(self.f.get(state),0)
        self.assertEqual(self.f.get(state+24),0xffffffde)
        status[0]=0
        self.f.call(self.s['FM_ShootingRequests_halfPress'])
        self.assertEqual(self.f.get(state),1)
        self.assertGreater(self.f.get(state+4),0)
        self.assertEqual(self.f.get(state+24),0)
    def test_unselected_and_suspended_feature_keep_stock_color(self):
        type(self).invalid=-34
        for selected,effective in ((0,0),(0,1),(1,0)):
            self.f.call(self.s['software_nd_warning_probe_selection'],(selected,effective))
            self.assertEqual(self.color(),1)
if __name__=='__main__':unittest.main()
