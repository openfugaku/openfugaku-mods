"""Step-1 overlay slots in DriverHarness. Stock raster/object append and
redraw queue are explicit boundaries; no consumer/stock input replacement.
"""
import struct
import unittest
from elftools.elf.elffile import ELFFile
if __package__:
    from . import test_overlay as base
else:
    from decomp.mods.lib.menu.tests import test_overlay as base

class AdapterTests(unittest.TestCase):
    var,key=base.OverlayTests.var,base.OverlayTests.key
    @classmethod
    def setUpClass(cls):
        cls.build=base.modtest.runtime(str(base.LIB/'tests/canvas-adapter'))
        cls.manifest=base.modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as f:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(f).get_section_by_name('.symtab').iter_symbols()}
    def call(self,name,*args):
        result=self.h.call(self.symbols[name],args,max_instructions=200_000)
        self.results.append(result);self.assertTrue(result['returned'],result.get('failure'))
        return result['return_value']
    def put(self,name,value):
        self.h.replace_payload(self.symbols[name],struct.pack('<i',value),reason='Declared adapter fixture option')
    def setUp(self):
        self.results=[];base.OverlayTests.setUp(self)
        self.raster=[];self.objects=0
        arena=self.h.alloc(128*0xd4,data=bytes(128*0xd4))
        def fill(c):
            bank=c.u32(self.symbols['ov48u_panel_font']);entry=self.symbols['ov48b_object_lists']+8*bank
            prev=c.u32(entry+4);obj=arena+self.objects*0xd4;self.objects+=1
            if prev:c.write(prev,struct.pack('<I',obj))
            else:c.write(entry,struct.pack('<I',obj))
            c.write(entry+4,struct.pack('<I',obj))
            self.raster.append(dict(args=[c.arg(i) for i in range(7)],
                bounds=struct.unpack('<4H',c.read(self.symbols['ov48b_palette']+0x3a,8))))
            c.write(self.symbols['ov48b_palette']+0x3a,bytes(8))
            return 0
        self.h.stub(self.symbols['overlay_fill_pixel_rectangle'],fill,
            label='Declared stock rectangle constructor; records args and appends scratch object')
        self.assertEqual(self.call('ad_mount'),0)
        self.assertEqual(self.var('x70_menu_overlay_item'),0) # Mount does not open/replace it.
        self.assertEqual(self.call('ad_open'),0)
    def array(self,name,n=5):return struct.unpack('<'+'I'*n,self.h.read(self.symbols[name],4*n))
    def test_one_mount_selects_each_graph_and_reads_body_each_pass(self):
        for slot in range(5):
            self.assertEqual(self.call('ad_select',1<<slot),0)
            self.call('x70_menu_overlay_aux')
        self.assertEqual(self.array('ad_draws'),(1,1,1,1,1))
        self.assertEqual(self.array('ad_bodies'),(1,1,1,1,1))
        self.call('ad_select',1);self.put('ad_dx',10);self.call('x70_menu_overlay_aux')
        self.assertEqual(self.raster[-3]['args'][:4],[154,258,238,321])
        self.assertEqual(self.array('ad_bodies')[0],2)
        self.assertEqual(self.var('x70_menu_overlay_item'),self.symbols['ad_overlay'])
    def test_slot_colors_alpha_clipping_and_consumer_draw_order(self):
        self.call('ad_select',1);self.call('x70_menu_overlay_aux')
        self.assertEqual(self.raster[0]['args'],[144,258,228,321,1,0,70])
        self.assertEqual([r['args'][5:] for r in self.raster],[[0,70],[7,128],[0x39,160]])
        self.assertTrue(all(r['bounds']==(144,258,328,80) for r in self.raster))
        self.assertEqual(self.array('ad_order',3),(1,10,2))
        self.call('ad_select',2);self.call('x70_menu_overlay_aux')
        self.assertEqual([r['args'][5:] for r in self.raster[-3:]],[[7,70],[0,128],[0x39,160]])
    def test_palette_bank_pane_and_stale_context_are_preserved(self):
        self.call('ad_select',1)
        self.h.write(self.symbols['ov48b_halfwords'],struct.pack('<8H',0,0,0,0,0,0,17,9)+b'\x01')
        state=[self.h.read(self.symbols[n],size) for n,size in [('ov48b_palette',0x48),('ov48b_halfwords',17),('ov48u_panel_font',4)]]
        self.call('x70_menu_overlay_aux')
        self.assertEqual(self.raster[0]['bounds'],(161,267,328,80))
        self.assertEqual(state,[self.h.read(self.symbols[n],size) for n,size in [('ov48b_palette',0x48),('ov48b_halfwords',17),('ov48u_panel_font',4)]])
        self.assertEqual(self.call('x70_canvas_fill',self.var('ad_context'),0,0,1,1,0,70),0xffffffff)
    def test_null_slot_input_leaves_existing_overlay_and_stock_routing_unchanged(self):
        self.call('ad_select',2)
        for key in (1,2,4,5,9,0x31,0x211):
            for phase in (0,0x40,0x80):self.assertEqual(self.key(key,phase),(0,key))
        self.assertEqual(self.key(3),(1,3))
        callbacks=self.var('ad_input')
        self.assertEqual(self.key(3,0x40),(1,3));self.assertEqual(self.key(3,0x80),(1,3))
        self.assertEqual(self.var('ad_input'),callbacks)
        self.assertEqual(self.array('ad_draws'),(0,0,0,0,0))
    def test_close_barrier_changed_is_noop_and_calls_no_body_or_draw(self):
        self.call('ad_select',1);before=len(self.posts)
        self.put('x70_menu_close_pending',1)
        self.call('ad_changed');self.call('x70_menu_overlay_aux')
        self.assertEqual(len(self.posts),before);self.assertEqual(self.array('ad_bodies'),(0,0,0,0,0))
        self.put('x70_menu_close_pending',0)
        self.call('ad_changed');self.call('ad_changed')
        self.assertEqual(len(self.posts),before+2) # Same immediate redraw semantics as menu_redraw.
    def test_budget_is_shared_prefix_flag_and_next_pass_keeps_slots(self):
        self.call('ad_select',6);self.put('ad_budget',1);self.call('x70_menu_overlay_aux')
        self.assertEqual(len(self.raster),80);self.assertEqual(self.call('ad_status')&1,1)
        self.assertEqual(self.array('ad_draws'),(0,1,1,0,0))
        self.call('ad_clear');self.assertEqual(self.call('ad_status'),0)
        self.objects=0
        for bank in range(20):self.h.write(self.symbols['ov48b_object_lists']+8*bank,bytes(8))
        self.raster=[];self.call('x70_menu_overlay_aux')
        self.assertEqual(len(self.raster),80);self.assertEqual(self.array('ad_draws'),(0,2,2,0,0))
    def test_invalid_body_flags_error_and_unmount_does_not_close_host(self):
        self.call('ad_select',1);self.put('ad_invalid',1)
        self.assertEqual(self.call('ad_render',0),0xffffffff)
        self.assertEqual(self.call('ad_status')&2,2);self.assertEqual(self.raster,[])
        self.assertEqual(self.call('ad_select',32),0xffffffff)
        self.assertEqual(self.call('ad_unmount'),0)
        self.assertEqual(self.var('x70_menu_overlay_item'),self.symbols['ad_overlay'])
        self.call('x70_menu_overlay_aux');self.assertEqual(self.array('ad_draws'),(0,0,0,0,0))
    def test_omitted_body_finishes_pass_without_resetting_another_slots_budget(self):
        self.call('ad_select',14);self.put('ad_budget',1);self.put('ad_omit',8)
        for omitted in (2,8):
            self.put('ad_omit',omitted)
            self.call('x70_menu_overlay_aux')
            self.assertEqual(len(self.raster),80)
            self.objects=0
            for bank in range(20):self.h.write(self.symbols['ov48b_object_lists']+8*bank,bytes(8))
            self.raster=[]
        self.assertEqual(self.array('ad_draws'),(0,1,2,1,0))
if __name__=='__main__':unittest.main(verbosity=2)
