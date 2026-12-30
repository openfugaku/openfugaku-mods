"""Legacy callback geometry/colors become stock GVFF, with no late icon draws."""
import json
from pathlib import Path
import struct
import sys
import unittest
from elftools.elf.elffile import ELFFile
from decomp.mods.lib.resources.tests import test_bitmaps as base
from tools.emulator.prepare.core_devices import system_timers
from tools.gvff import GVFF
from decomp.mods.lib.resources.tests.check_menu_icons import record_declarations

LIB=Path(__file__).resolve().parents[1]

class MenuIconTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=base.modtest.runtime(str(LIB/'tests/menu-icon-fixture'))
        cls.manifest=base.modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        cls.stock=base.modtest.mod.build.read_symbols('app')
    def setUp(self):
        base.BitmapTests.setUp(self)
        self.h.attach(system_timers())
    def call(self,name,*args):
        saved={n:0x2468ace0 for n,r in base.NAMES.items() if r in base.GENERAL[4:12]}
        limit = 20_000_000 if name == 'x70_menu_bind' else 200_000
        result=self.h.call(self.symbols.get(name,name),args,record_stores=True,coverage=True,
            registers=dict(saved,fpexc=1<<30,cpacr=15<<20),max_instructions=limit)
        self.results.append(result)
        self.assertTrue(result['returned'],result['failure']);self.assertIsNone(result['failure'])
        for n,v in saved.items():self.assertEqual(result['registers'][n],v)
        return result['return_value']
    def put(self,address,value):
        data=struct.pack('<I',value)
        physical=address&~0x40000000
        if any(p['address']<=physical and physical+4<=p['address']+p['length'] for p in self.h.payloads):
            self.h.replace_payload(address,data,reason='Declared selected theme and style-scope fixture')
        else:self.h.write(address,data)
    def setup_icon(self,item,binding,selected):
        self.call('x70_menu_bind',self.symbols[binding])
        self.call('menu_theme_style_mod_rows')
        node=int.from_bytes(self.h.read(self.symbols[binding],4),'little')
        row=int.from_bytes(self.h.read(self.symbols[binding]+12,4),'little')
        self.put(0xc90900,node);self.put(0xc90908,row if selected else 0)
        self.put(0xc91c68,1)
        return self.call('x70_menu_item_bitmap',self.symbols[item])
    def vector(self,rid):
        width,height,data,size=struct.unpack('<HHII',self.h.read(rid+4,12))
        return width,height,GVFF.parse(self.h.read(data,size))
    def stock_rectangle(self,rectangle,anchor):
        x,y,w,h=rectangle
        scratch=self.h.alloc(12,data=struct.pack('<2f2H',x,y,w,h))
        self.call(self.stock['ov48b_transform_geometry'],0,scratch,scratch+4,scratch+8,scratch+10)
        x,y,w,h=struct.unpack('<2f2H',self.h.read(scratch,12))
        origin=self.h.alloc(12,data=struct.pack('<2f2H',anchor,0,0,0))
        self.call(self.stock['ov48b_transform_geometry'],0,origin,origin+4,origin+8,origin+10)
        ox,oy=struct.unpack('<2f',self.h.read(origin,8));x-=ox;y-=oy
        return (x,-y,x+w,-y,x+w,-y-h,x,-y-h)
    def icon_layout(self):
        return struct.unpack('<8I',self.h.read(self.symbols['menu_icon_item_layout'],32))
    def log_block(self):
        return int.from_bytes(self.h.read(self.symbols['FM_Log_state'],4),'little')
    def log_capacity(self):
        return int.from_bytes(self.h.read(self.log_block()+12,4),'little')
    def log_sequence(self):
        return int.from_bytes(self.h.read(self.log_block()+4,4),'little')
    def test_repeated_row_and_choice_preparation_does_not_append_event_history(self):
        rid=self.setup_icon('callback_icon_list','x70_menu_shooting',1)
        item=self.symbols['callback_icon_list']
        resources=[rid]+[self.call('x70_menu_choice_bitmap',item,index) for index in range(2)]
        before=self.log_sequence()
        for _ in range(3):
            for resource in resources:
                self.call('x70_bitmap_prepare',resource)
        self.assertEqual(self.log_sequence(),before)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['x70_menu_status'],4),'little'),0)
        block=self.log_block();capacity=self.log_capacity()
        self.assertEqual(self.h.read(block+16+capacity*40,244*4),bytes(244*4))
    def test_every_linked_callback_fits_its_declared_storage(self):
        self.call('menu_theme_style_mod_rows')
        report=record_declarations(self.h,self.symbols,self.call)
        self.assertEqual(len(report),12,'two fixture row callbacks and ten logical choice callbacks')
        report_path=LIB/'out/tests/menu-icons/declaration-check.json'
        report_path.parent.mkdir(parents=True,exist_ok=True)
        report_path.write_text(json.dumps(report,indent=2)+'\n')
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['x70_menu_status'],4),'little'),0)
    def test_missing_storage_fails_check_and_keeps_the_row(self):
        item=self.symbols['callback_icon_list'];storage_offset=self.icon_layout()[2]
        self.put(item+storage_offset,0)
        with self.assertRaisesRegex(AssertionError,'callback_icon_list: row icon callback has no storage'):
            record_declarations(self.h,self.symbols,self.call)
        self.call('x70_menu_bind',self.symbols['x70_menu_shooting'])
        self.assertNotEqual(self.call('x70_menu_item_node',item),0,'missing icon storage must retain the row')
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['x70_menu_status'],4),'little')&16,16)
    def test_capacity_overflow_fails_check_and_sets_menu_status(self):
        item=self.symbols['callback_icon_list'];storage_offset=self.icon_layout()[2]
        storage=int.from_bytes(self.h.read(item+storage_offset,4),'little')
        self.put(storage+4,4) # Explicit undersized declaration: callback needs five spans.
        before=self.log_sequence()
        with self.assertRaisesRegex(AssertionError,'callback_icon_list: row icon 0 recorded 5/4 rectangles, error=1'):
            record_declarations(self.h,self.symbols,self.call)
        sequence=self.log_sequence()
        self.assertEqual(sequence,before+1)
        block=self.log_block();capacity=self.log_capacity()
        record=struct.unpack('<10I',self.h.read(block+16+(sequence-1)%capacity*40,40))
        self.assertEqual(record[5:8],(item,16,0))
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['x70_menu_status'],4),'little')&16,16)
        self.call('x70_menu_bind',self.symbols['x70_menu_shooting'])
        self.assertNotEqual(self.call('x70_menu_item_node',item),0,'an icon overflow must retain the row')
    def test_swatch_overflow_fails_check_and_sets_menu_status(self):
        item=self.symbols['menu_style_item'];storage_offset=self.icon_layout()[4]
        storage=int.from_bytes(self.h.read(item+storage_offset,4),'little')
        self.put(storage+4,7) # Explicit undersized swatch: callback needs eight spans.
        self.call('menu_theme_style_mod_rows')
        with self.assertRaisesRegex(AssertionError,'menu_style_item: choice icon 0 recorded 8/7 rectangles, error=1'):
            record_declarations(self.h,self.symbols,self.call)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['x70_menu_status'],4),'little')&16,16)
    def test_popup_selection_uses_logical_index_after_the_hidden_record(self):
        if not self.symbols.get('x70_menu_choice_index'):
            self.skipTest('automatic settings adapter is not linked in this build')
        item=self.symbols['callback_icon_list']
        self.call('x70_menu_bind',self.symbols['x70_menu_shooting'])
        node=self.call('x70_menu_item_node',item);self.assertNotEqual(node,0)
        self.put(0xc90900,node);self.put(0xc90908,2);self.put(0xc91c68,1)
        self.assertEqual(self.call('x70_menu_choice_index',item),1)
        for index,selected in ((0,0),(1,1)):
            rid=self.call('x70_menu_choice_bitmap',item,index)
            self.call('x70_bitmap_prepare',rid)
            self.assertEqual(int.from_bytes(self.h.read(self.symbols['menu_icon_choice_selected'],4),'little'),selected)
        item=self.symbols['callback_icon_dimmed'];node=self.call('x70_menu_item_node',item)
        self.assertNotEqual(node,0)
        resource=self.call('x70_menu_internal_text_resource',item,1,0,49)
        self.put(0xc90900,node)
        for raw,logical,dimmed in ((1,0,1),(2,1,0)):
            self.put(0xc90908,raw)
            self.assertEqual(self.call('x70_menu_choice_index',item),logical)
            record=self.call('x70_text_view',resource,self.h.alloc(40))
            self.assertEqual(self.call('pool_dimmed',record),dimmed)
    def test_real_theme_swatches_keep_all_fixed_rgb_and_stable_ids(self):
        self.call('menu_theme_style_mod_rows')
        item=self.symbols['menu_style_item']
        for index in range(5):
            self.put(self.symbols['x70_menu_style_selected'],index)
            self.put(self.symbols['menu_theme_depth'],1)
            original=[]
            self.h.stub(self.stock['ov48b_create_resource'],lambda ctx:
                original.append((tuple(ctx.arg(i) for i in range(4)),ctx.read(self.stock['ov48b_palette']+24,4))) or 0,
                label='declared stock rectangle-object boundary: observe swatch spans and fixed RGBA')
            self.call('menu_style_choice_icon',item,index,0,0,0)
            rid=self.call('x70_menu_choice_bitmap',item,index)
            self.call('x70_bitmap_prepare',rid)
            _,_,vector=self.vector(rid)
            self.assertEqual(len(vector.paths),8)
            for path,((x,y,w,h),color) in zip(vector.paths,original):
                self.assertEqual(path.coordinates,self.stock_rectangle((x+266,y,w,h),266))
                paint=vector.paints[path.words[4]].parameters
                rgba=tuple(round(max(0,min(1,value))*255) for value in paint[:4])
                self.assertEqual(rgba,tuple(reversed(color)))
            before=vector.serialize()
            for theme in range(5):
                self.put(self.symbols['x70_menu_style_selected'],theme)
                self.assertEqual(self.call('x70_menu_choice_bitmap',item,index),rid)
                self.call('x70_bitmap_prepare',rid)
                self.assertEqual(self.vector(rid)[2].serialize(),before)
            self.h.unstub(self.stock['ov48b_create_resource'])

if __name__=='__main__':unittest.main()
