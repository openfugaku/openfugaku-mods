"""Bounded value catalogs, normalized persistence, and generic action bindings on ARM."""
from pathlib import Path
import json
import struct
import unittest
import pytest
from elftools.elf.elffile import ELFFile

DIRECTORY=Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from decomp.mods.aspect_ratio.tests.aspect_ratios import OPTIONAL, PRESETS, ratio

SPECS=('aspect-ratio','surround-view','desqueeze','desqueeze-jpeg','framing-guideline','controls')

class CustomAspectRatioTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.shared('x70-release')
        cls.stock_and_mod_symbols = modtest.mod.build.read_symbols('app')
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.stock_and_mod_symbols.update({s.name: s['st_value'] for s in
                                             ELFFile(stream).get_section_by_name('.symtab').iter_symbols()})
    @classmethod
    def prepare_fixture(cls):
        f = NativeFixture(cls.build, extra_sections=('overlay4a', 'overlay4b'),
                          stages=('overlays',), menu_posts='drain')
        f.symbols = cls.stock_and_mod_symbols.copy()
        f.put(f.symbols['ui_input_settings'],1)
        for name in ('ui_apply_setting','playback_post_event_41e9','ui_save_aspect_input_code',
                     'ui_reconcile_record_setting_availability','ui_reset_and_save_electronic_zoom_position','ui_input_swap_state'):
            f.h.stub(f.symbols[name],0,label='Isolated UI/profile service boundary')
        return f
    def setUp(self):
        self.f=self.prepare_fixture()
        self.symbols=self.f.symbols
        self.assertEqual(self.f.get(self.symbols['x70_menu_status']),0)
        self.assertEqual(self.f.get(self.symbols['x70_qfn_actions_status']),0)
    def call(self,name,*args):return self.f.call(self.symbols[name],args)
    def values(self,enabled=1):
        return [self.call('shape_aspect_ratio_at',i,enabled) for i in range(self.call('shape_aspect_ratio_count',enabled))]
    def current(self):return self.f.get(self.symbols['shape_aspect_ratio'])
    def revision(self):return self.f.get(self.symbols['catalog_revision'])
    def decode(self,document):
        text=json.dumps(document).encode();buffer=self.f.h.alloc(len(text)+1,data=text+b'\0')
        descriptor=self.f.h.read(self.symbols['shape_settings'],16)
        decode=struct.unpack_from('<I',descriptor,8)[0]
        return self.f.call(decode,(buffer,len(text)))
    def test_editor_initialization_preserves_the_kernel_interface_below_the_boot_stack(self):
        # X70 kernel0 starts with SP=0x400626c0. Its current-interface callback
        # is at physical 0x61e98 (stock initializer 0x408b4). Recursive menu
        # construction must not spill its local row arrays into that table.
        guard=bytes.fromhex('c0120400d0120400ec12040008130400')
        fixture=NativeFixture(self.build,extra_sections=('overlay4a','overlay4b'),
            extra_ram_fixture=((0x61e98,guard),),init_stack_pointer=0x400626c0)
        try:self.assertEqual(fixture.h.read(0x61e98,len(guard)),guard)
        finally:fixture.h.board.close()
    def test_presets_are_sorted_and_portrait_is_custom(self):
        self.assertEqual(self.values(),list(PRESETS))
        self.assertEqual(self.call('shape_aspect_ratio_custom',ratio(3,4)),0)
        self.assertEqual(self.call('shape_aspect_ratio_edit',0,ratio(3,4)),1)
        self.assertEqual(self.values(),[*PRESETS,ratio(3,4)])
    def test_optional_presets_start_disabled_and_opt_in(self):
        for value in OPTIONAL:
            self.assertNotIn(value,self.values())
            self.assertIn(value,self.values(0))
            self.assertEqual(self.call('shape_aspect_ratio_enable',value,1),1)
            self.assertIn(value,self.values())
        self.call('FM_AspectChoice_select',OPTIONAL[0])
        self.assertEqual(self.current(),OPTIONAL[0])
        self.assertEqual(self.call('shape_aspect_ratio_enable',OPTIONAL[0],0),1)
        self.assertNotIn(OPTIONAL[0],self.values())
        self.assertNotEqual(self.current(),OPTIONAL[0])
        self.assertEqual(self.decode({'enabled_aspect_ratios':[{'width':239,'height':100}]}),1)
        self.assertIn(OPTIONAL[0],self.values())
        self.assertNotIn(OPTIONAL[1],self.values())
        for invalid in ({'disabled_aspect_ratios':[{'width':239,'height':100}]},
                        {'enabled_aspect_ratios':[{'width':3,'height':2}]},
                        {'aspect_ratio':{'width':37,'height':20}}):
            with self.subTest(invalid=invalid):self.assertEqual(self.decode(invalid),(-22)&0xffffffff)
    def test_normalization_duplicates_and_eight_entry_limit(self):
        for width,height in ((4,2),(3,4),(2,3),(9,16),(21,9),(4,5),(5,3),(9,5)):
            self.assertEqual(self.call('shape_aspect_ratio_edit',0,ratio(width,height)),1)
        self.assertIn(ratio(2,1),self.values())
        self.assertEqual(self.call('shape_aspect_ratio_count',0),19)
        self.assertEqual(self.call('shape_aspect_ratio_edit',0,ratio(11,7)),0)
        self.assertEqual(self.call('shape_aspect_ratio_edit',0,ratio(6,4)),0)
        self.assertEqual(self.call('shape_aspect_ratio_edit',0,ratio(8,4)),0)
        self.assertEqual(self.call('shape_aspect_ratio_delete',ratio(2,1)),1)
        self.assertEqual(self.call('shape_aspect_ratio_edit',0,ratio(11,7)),1)
    def test_disabled_selection_and_last_enabled_protection(self):
        self.call('FM_AspectChoice_select',ratio(4,3))
        self.assertEqual(self.current(),ratio(4,3))
        self.assertEqual(self.call('shape_aspect_ratio_enable',ratio(4,3),0),1)
        self.assertEqual(self.current(),ratio(5,4))
        self.assertNotIn(ratio(4,3),self.values())
        self.assertIn(ratio(4,3),self.values(0))
        self.call('FM_AspectChoice_select',ratio(4,3))
        self.assertEqual(self.current(),ratio(5,4))
        for value in list(self.values())[:-1]:self.assertEqual(self.call('shape_aspect_ratio_enable',value,0),1)
        last=self.values()[0]
        self.assertEqual(self.call('shape_aspect_ratio_enable',last,0),0)
        self.assertEqual(self.values(),[last])
    def snapshot(self):
        buffer=self.f.h.alloc(24)
        labels=[]
        for enabled in (0,1):
            values=self.values(enabled);rows=[]
            for index in range(len(values)):
                self.call('shape_aspect_ratio_label_at',index,enabled,buffer)
                rows.append(self.f.h.read(buffer,24).split(b'\0',1)[0])
            labels.append(tuple(rows))
        return (self.call('shape_aspect_ratio_count',0),self.call('shape_aspect_ratio_count',1),
                tuple(self.values(0)),tuple(self.values(1)),*labels,self.current())
    def test_snapshot_rebuilds_after_every_catalog_mutation_and_before_fallbacks(self):
        self.call('FM_AspectChoice_select',ratio(4,3))
        before=self.snapshot()
        revision=self.revision()
        self.assertEqual(self.call('shape_aspect_ratio_enable',ratio(4,3),0),1)
        self.assertEqual(self.revision(),revision+1)
        self.assertEqual(self.current(),ratio(5,4))
        self.assertNotIn(ratio(4,3),self.values(1))
        self.assertNotEqual(self.snapshot(),before)
        self.assertEqual(self.call('shape_aspect_ratio_enable',ratio(4,3),1),1)
        self.assertEqual(self.revision(),revision+2)

        self.assertEqual(self.call('shape_aspect_ratio_enable',OPTIONAL[0],1),1)
        self.assertEqual(self.revision(),revision+3)
        self.assertIn(OPTIONAL[0],self.values(1))
        self.call('FM_AspectChoice_select',OPTIONAL[0])
        self.assertEqual(self.call('shape_aspect_ratio_enable',OPTIONAL[0],0),1)
        self.assertEqual(self.revision(),revision+4)
        self.assertEqual(self.current(),ratio(47,20))

        self.assertEqual(self.call('shape_aspect_ratio_edit',0,ratio(2,1)),1)
        self.assertEqual(self.revision(),revision+5)
        self.call('FM_AspectChoice_select',ratio(2,1))
        self.assertEqual(self.call('shape_aspect_ratio_edit',ratio(2,1),ratio(3,4)),1)
        self.assertEqual(self.revision(),revision+6)
        self.assertEqual(self.current(),ratio(16,9))
        self.assertIn(ratio(3,4),self.values(1))
        self.call('FM_AspectChoice_select',ratio(3,4))
        self.assertEqual(self.call('shape_aspect_ratio_delete',ratio(3,4)),1)
        self.assertEqual(self.revision(),revision+7)
        self.assertEqual(self.current(),ratio(1,1))
        self.assertNotIn(ratio(3,4),self.values(0))

        self.assertEqual(self.decode({'custom_aspect_ratios':[{'width':2,'height':1}],
            'disabled_aspect_ratios':[{'width':14,'height':12}],
            'enabled_aspect_ratios':[{'width':239,'height':100}]}),1)
        self.assertEqual(self.revision(),revision+8)
        self.assertIn(ratio(2,1),self.values(1))
        self.assertIn(OPTIONAL[0],self.values(1))
        self.assertNotIn(ratio(7,6),self.values(1))
    def test_rejected_catalog_changes_leave_snapshot_unchanged(self):
        before=self.snapshot()
        revision=self.revision()
        self.assertEqual(self.call('shape_aspect_ratio_edit',0,ratio(6,4)),0)
        self.assertEqual(self.call('shape_aspect_ratio_delete',ratio(2,1)),0)
        self.assertEqual(self.decode({'custom_aspect_ratios':[{'width':2,'height':1},{'width':4,'height':2}]}),(-22)&0xffffffff)
        self.assertEqual(self.revision(),revision)
        self.assertEqual(self.snapshot(),before)
        for value in self.values(1)[:-1]:self.assertEqual(self.call('shape_aspect_ratio_enable',value,0),1)
        revision=self.revision()
        before=self.snapshot()
        last=self.values(1)[0]
        self.assertEqual(self.call('shape_aspect_ratio_enable',last,0),0)
        self.assertEqual(self.revision(),revision)
        self.assertEqual(self.snapshot(),before)
        self.assertEqual(self.call('shape_aspect_ratio_enable',last,1),1)
        self.assertEqual(self.revision(),revision)
    def test_snapshot_labels_cover_presets_and_edited_custom_ratios(self):
        buffer=self.f.h.alloc(24)
        index=self.values(0).index(ratio(65,24))
        self.assertEqual(self.call('shape_aspect_ratio_index',ratio(130,48),0),index)
        self.assertEqual(self.call('shape_aspect_ratio_preset_at',index,0),1)
        self.call('shape_aspect_ratio_label_at',index,0,buffer)
        self.assertEqual(self.f.h.read(buffer,24).split(b'\0',1)[0],b'65:24 TX-1 (XPAN)')
        self.assertEqual(self.call('shape_aspect_ratio_edit',0,ratio(2,1)),1)
        index=self.values(0).index(ratio(2,1))
        self.assertEqual(self.call('shape_aspect_ratio_preset_at',index,0),(-1)&0xffffffff)
        self.call('shape_aspect_ratio_label_at',index,0,buffer)
        self.assertEqual(self.f.h.read(buffer,24).split(b'\0',1)[0],b'2:1')
        self.assertEqual(self.call('shape_aspect_ratio_edit',ratio(2,1),ratio(3,4)),1)
        index=self.values(0).index(ratio(3,4))
        self.call('shape_aspect_ratio_label_at',index,0,buffer)
        self.assertEqual(self.f.h.read(buffer,24).split(b'\0',1)[0],b'3:4')
    def test_editor_checkbox_refreshes_native_rows_before_the_next_fn_picker(self):
        row=self.symbols['aspect_ratio_editor__rows__row0_page_item']
        owner=self.symbols['shape_aspect_item']
        menu=json.loads((self.build/'menu-manifest.json').read_text())
        activate=next(item['activate'] for item in menu['items'] if item['address']==row)
        popup=self.call('x70_menu_item_node',owner)
        children=self.f.get(popup+24)
        self.assertEqual(self.call('x70_menu_item_bitmap',row),0xff0003c5)
        self.assertEqual(self.f.call(activate,(row,0x10)),1)
        self.assertEqual(self.call('x70_menu_item_bitmap',row),0xff000665)
        self.assertEqual([self.f.get(children+i*8) for i in range(10)],
            [0x7ffffffd,*range(8),0x7ffffffe])
        self.assertEqual(self.call('x70_menu_item_value_resource',row),0)
        self.assertEqual(self.f.call(activate,(row,0x10)),1)
        self.assertEqual([self.f.get(children+i*8) for i in range(11)],
            [0x7ffffffd,*range(9),0x7ffffffe])
    def test_custom_edit_preserves_disabled_state_and_values_do_not_alias_slots(self):
        self.call('shape_aspect_ratio_edit',0,ratio(2,1))
        self.call('shape_aspect_ratio_edit',0,ratio(3,4))
        self.call('shape_aspect_ratio_enable',ratio(2,1),0)
        self.assertEqual(self.call('shape_aspect_ratio_edit',ratio(2,1),ratio(9,5)),1)
        self.assertEqual(self.call('shape_aspect_ratio_enabled',ratio(9,5)),0)
        self.assertEqual(self.call('shape_aspect_ratio_delete',ratio(9,5)),1)
        self.assertEqual(self.call('shape_aspect_ratio_custom',ratio(3,4)),1)
        self.assertEqual(self.call('shape_aspect_ratio_enabled',ratio(3,4)),1)
    def test_strict_decode_normalizes_and_rejects_without_partial_publication(self):
        document={'aspect_ratio':{'width':6,'height':4},
            'custom_aspect_ratios':[{'width':4,'height':2}],
            'disabled_aspect_ratios':[{'width':14,'height':12}]}
        self.assertEqual(self.decode(document),1)
        self.assertEqual(self.current(),ratio(3,2))
        self.assertIn(ratio(2,1),self.values())
        self.assertNotIn(ratio(7,6),self.values())
        for invalid in (
            {'custom_aspect_ratios':[{'width':2,'height':1},{'width':4,'height':2}]},
            {'custom_aspect_ratios':[{'width':6,'height':4}]},
            {'aspect_ratio':{'width':0,'height':1}},
            {'aspect_ratio':{'width':65536,'height':1}},
            {'aspect_ratio':{'width':65535,'height':1}},
            {'disabled_aspect_ratios':[{'width':3,'height':4}]},
            {'aspect':'3_2'},
        ):
            with self.subTest(invalid=invalid):
                self.assertNotEqual(self.decode(invalid),1)
                self.assertIn(ratio(2,1),self.values())
                self.assertNotIn(ratio(7,6),self.values())
    def test_generic_action_names_follow_proportions_across_catalog_changes(self):
        self.call('shape_aspect_ratio_edit',0,ratio(2,1))
        name=self.f.h.alloc(13,data=b'aspect_ratio\0')
        action=self.call('x70_qfn_binding_named',name)
        text=self.f.h.alloc(4,data=b'2:1\0')
        key=self.call('action_named',action,text)
        self.assertNotEqual(key,0xffffffff)
        self.assertEqual(self.call('action_apply',action,key),1)
        self.assertEqual(self.current(),ratio(2,1))
        self.call('shape_aspect_ratio_edit',0,ratio(3,1))
        key=self.call('action_named',action,text)
        self.assertEqual(self.call('action_apply',action,key),1)
        self.assertEqual(self.current(),ratio(2,1))
        self.call('shape_aspect_ratio_enable',ratio(2,1),0)
        self.assertEqual(self.call('action_named',action,text),0xffffffff)
        self.call('shape_aspect_ratio_enable',ratio(2,1),1)
        self.assertNotEqual(self.call('action_named',action,text),0xffffffff)
    def test_dynamic_catalog_reads_preserve_prepared_native_fn_captions(self):
        for width,height in ((2,1),(3,4),(2,3),(9,16),(7,3),(4,5),(5,3),(11,7)):
            self.assertEqual(self.call('shape_aspect_ratio_edit',0,ratio(width,height)),1)
        name=self.f.h.alloc(13,data=b'aspect_ratio\0')
        binding=self.call('x70_qfn_binding_named',name)
        self.assertEqual(self.call('x70_qfn_fn_frontend_prepare',binding),0)
        owner=self.symbols['action_shape_aspect']
        self.assertEqual(self.call('x70_qfn_assign',5,owner),0)
        # The Focal direct picker uses the binding's popup. The stock Fn
        # alias is only populated by a build without the direct presenter.
        node=self.f.get(binding+32)  # struct x70_qfn_binding.popup on ARM32
        self.assertEqual(self.call('x70_qfn_fn_assignment_read',0x197,0),self.f.get(node+8))
        records=self.f.get(node+28)
        self.assertEqual(self.call('action_count',binding),17)
        # qfn_action reserves row zero for BLANK. The 17 choices occupy
        # rows 1 through 17, with word 6 mirroring the caption in word 1.
        rows=[records+index*32 for index in range(1,18)]
        captions=[self.f.get(row+4) for row in rows]
        self.assertNotIn(0,captions)
        self.assertEqual(len(set(captions)),17)
        def prepared():
            return [(self.f.get(row+20),self.f.get(row+24)) for row in rows]
        expected=[(caption,caption) for caption in captions]
        self.assertEqual(prepared(),expected)
        self.assertEqual(self.call('FM_QFn_beginDirectPicker',binding,0),0)
        self.assertEqual(prepared(),expected)
        self.call('FM_QFn_endDirectPicker',0)
    def test_arbitrary_portrait_and_panorama_dimensions(self):
        output=self.f.h.alloc(8)
        for width,height in ((3,4),(2,3),(21,9),(2,1),(1,8)):
            value=ratio(width,height)
            for size,(source_width,source_height) in enumerate(((4896,3264),(3456,2304),(2496,1664))):
                self.assertEqual(self.call('image_size_dimensions',size,value,output,output+4),1)
                w,h=self.f.get(output),self.f.get(output+4)
                self.assertTrue(16<=w<=source_width and 8<=h<=source_height)
                self.assertEqual(w%16,0);self.assertEqual(h%8,0)
                self.assertLessEqual(abs(w*height-h*width),16*max(width,height))

if __name__=='__main__':unittest.main()
