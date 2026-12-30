"""Native glyph/object contract; real raster proof is canvas_native_render.py."""
import json
import struct
import unittest
from unittest.mock import patch
from elftools.elf.elffile import ELFFile
from . import test_overlay as base


class CanvasTextTests(unittest.TestCase):
    var=base.OverlayTests.var
    @classmethod
    def setUpClass(cls):
        cls.build=base.modtest.runtime(base.LIB/'tests/canvas-native')
        cls.manifest=base.modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
    def setUp(self):
        self.calls=[]
        harness=base.FirmwareHarness
        def with_resources(**kwargs):
            kwargs['sections']=('kernel0','resources2','section4','section5','overlay48')
            return harness(**kwargs)
        with patch.object(base,'FirmwareHarness',with_resources):
            base.OverlayTests.setUp(self)
        self.call('ov48b_reset_object_banks')
        # The declared configure/metrics stubs represent an initialized font
        # engine. Its actual handle field follows library_handle at +4.
        self.h.write(self.symbols['ov48b_font_engine']+4,struct.pack('<I',1))
        self.configurations=[]
        def configure(ctx):
            self.configurations.append(struct.unpack('<2I',ctx.read(ctx.arg(0),8)))
            return 1
        # cell_metrics: W is one configured cell wide, as in the stock font.
        self.cell_metrics=False
        def metrics(ctx):
            raw=ctx.read(ctx.arg(0),258)
            glyphs=list(struct.unpack('<129H',raw));glyphs=glyphs[:glyphs.index(0)]
            wide=self.configurations[-1][0] if self.cell_metrics and self.configurations else 30
            width=sum(wide if c==ord('W') else 5 for c in glyphs)
            ctx.write(ctx.arg(1),struct.pack('<3I',width,30,0))
            return 1
        self.h.stub(self.symbols['ov48b_configure_font'],configure,
                    label='Declared font configuration boundary; native pixel proof uses stock font engine')
        self.h.stub(self.symbols['ov48b_get_text_metrics'],metrics,
                    label='Declared proportional metric fixture W=30/i=5; native proof uses actual metrics')
    def call(self,name,*args):
        result=self.h.call(self.symbols.get(name,name),args,max_instructions=500000,record_stores=True,coverage=True)
        self.calls.append(result);self.assertTrue(result['returned'],result['failure'])
        self.assertIsNone(result['failure']);return result['return_value']
    def object(self):
        tail=int.from_bytes(self.h.read(0x184bcf8+12,4),'little')
        return tail,self.h.read(tail,0xd4)
    def draw(self,role=1,x=200,y=225):return self.call('native_probe',2,role,x,y)
    def row_objects(self):
        """Text objects of every bank, in append order within a bank: (x, cell width, text)."""
        out=[]
        for bank in range(20):
            node=int.from_bytes(self.h.read(self.symbols['ov48b_object_lists']+8*bank,4),'little')
            while node:
                raw=self.h.read(node,0x34)
                text=int.from_bytes(raw[12:16],'little')
                if int.from_bytes(raw[20:24],'little')==1 and text:
                    units=struct.unpack('<32H',self.h.read(text,64));units=units[:units.index(0)]
                    out.append((struct.unpack_from('<h',raw,0x30)[0],struct.unpack_from('<H',raw,0x1c)[0],
                                ''.join(map(chr,units))))
                node=int.from_bytes(raw[0:4],'little')
        return out
    def test_a_row_value_never_reaches_its_label(self):
        self.cell_metrics=True
        self.call('native_probe',0)
        # Label at x 100, twelve cells: ends at 460. Value end 617, gap 12.
        for long,expected in ((0,'WW'),(1,'WWWWWWWW')):
            with self.subTest(long=long):
                self.call('ov48b_reset_object_banks')
                self.call('native_probe',30,long,0)
                (label_x,label_cell,label),(value_x,cell,value)=self.row_objects()[-2:]
                self.assertEqual((label_x,label_cell,label),(100,30,'W'*12))
                self.assertEqual(value,expected)
                self.assertEqual(value_x+cell*len(value),617,'still right-aligned at the value end')
                self.assertGreaterEqual(value_x,100+12*30+12,'clear of the label')
                self.assertEqual(cell,30 if not long else (617-12-460)//8)
        # No room at all: a label ending at 610 leaves no value.
        self.call('ov48b_reset_object_banks')
        self.call('native_probe',30,1,1)
        self.assertEqual([text for _,_,text in self.row_objects()],['W'*17])
    def test_proportional_unicode_and_provider_refresh_recycle_the_buffer(self):
        self.call('native_probe',0)
        self.assertEqual(self.draw(),1);_,first=self.object()
        pointer=int.from_bytes(first[12:16],'little')
        self.assertEqual(self.h.read(pointer,6),b'W\0W\0\0\0')
        self.assertEqual(self.configurations[-1],(30,30))
        self.call('native_probe',4,1);self.assertEqual(self.draw(),1);_,second=self.object()
        self.assertEqual(int.from_bytes(second[12:16],'little'),pointer)
        self.assertEqual(self.h.read(pointer,6),b'i\0i\0\0\0')
        self.assertEqual(self.var('native_provider_calls'),2)
        self.assertNotIn(self.symbols['overlay_draw_ascii_text'],self.calls[-1]['executed'])
    def test_right_and_center_use_proportional_metrics_and_role_clip(self):
        self.call('native_probe',0)
        for align,x in ((0,300),(1,240),(2,270)):
            self.assertEqual(self.call('native_probe',3,align),1)
            _,raw=self.object()
            self.assertEqual(struct.unpack_from('<2h',raw,0x30),(x,200))
            self.assertEqual(struct.unpack_from('<4H',raw,0x34),
                ((300,200,250,30),(50,200,250,30),(175,200,250,30))[align])
    def test_stock_role_metrics_and_caller_state_restored(self):
        self.call('native_probe',0)
        bank=self.symbols['ov48u_panel_font'];palette=self.symbols['ov48b_palette'];pane=self.symbols['ov48b_halfwords']
        self.call('overlay_select_panel_font',7)
        self.h.write(pane,struct.pack('<8H',0,0,0,0,0,0,17,9)+b'\1')
        saved=(self.h.read(bank,4),self.h.read(palette,0x68),self.h.read(pane,17))
        for role,metric in ((0,(30,30)),(1,(30,30)),(2,(21,24)),(3,(30,30))):
            self.assertEqual(self.draw(role),1);_,raw=self.object()
            self.assertEqual(struct.unpack_from('<2H',raw,0x1c),metric)
            self.assertEqual(raw[0x57:0x5b],bytes((255,255,255,255)) if role in (0,3) else bytes((0,0,0,255)))
            self.assertEqual(raw[0x5b:0x5f],bytes((255,255,255,0)) if role in (0,3) else bytes(4))
            self.assertEqual(saved,(self.h.read(bank,4),self.h.read(palette,0x68),self.h.read(pane,17)))
    def test_hidden_close_and_invalid_role_never_call_provider(self):
        self.assertEqual(self.draw(),0);self.assertEqual(self.var('native_provider_calls'),0)
    def test_repeated_text_and_plates_append_in_one_stock_bank_in_call_order(self):
        self.call('native_probe',0)
        previous=int.from_bytes(self.h.read(0x184bcf8+12,4),'little')
        self.assertEqual(self.call('native_probe',8),4)
        address=int.from_bytes(self.h.read(previous,4),'little') if previous else int.from_bytes(self.h.read(0x184bcf8+8,4),'little')
        objects=[]
        while address:
            self.assertNotIn(address,[p for p,_ in objects])
            raw=self.h.read(address,0xd4);objects.append((address,raw))
            address=int.from_bytes(raw[:4],'little')
        self.assertEqual(len(objects),4)
        kinds=[int.from_bytes(raw[20:24],'little') for _,raw in objects]
        self.assertEqual(kinds[1::2],[1,1])
        self.assertEqual(kinds[0],kinds[2]);self.assertNotEqual(kinds[0],1)
        self.assertTrue(all(raw[0x56]==1 for _,raw in objects))
        self.assertTrue(all(int.from_bytes(raw[4:8],'little')==0 for _,raw in objects))
        self.assertEqual(objects[1][1][12:16],objects[3][1][12:16])
    def test_help_keys_use_native_glyphs_without_ascii_or_pill_fills(self):
        self.call('native_probe',0)
        # The decompressed catalog is boot RAM, absent from an isolated
        # harness. This exact footer advance is measured in the stock boot
        # receipt; native comparisons use the real initialized catalog.
        self.h.load_ram(((0x6103e0+0x814*8,struct.pack('<hbBI',580,1,0,0)),))
        for key in range(9):
            self.assertEqual(self.call('native_probe',6,key),1)
            _,obj=self.object();pointer=int.from_bytes(obj[12:16],'little')
            self.assertEqual(struct.unpack('<2H',self.h.read(pointer,4)),(0xe120,0xf000+key))
            self.assertEqual(struct.unpack_from('<2H',obj,0x1c),(30,36))
            self.assertNotIn(self.symbols['overlay_draw_ascii_text'],self.calls[-1]['executed'])
            self.assertNotIn(self.symbols['overlay_fill_pixel_rectangle'],self.calls[-1]['executed'])
        self.assertEqual(self.call('native_probe',6,9),0xffffffff)
        self.call('native_probe',0);self.assertEqual(self.draw(5),0xffffffff)
        self.assertEqual(self.var('native_provider_calls'),0)
        self.h.replace_payload(self.symbols['x70_menu_close_pending'],struct.pack('<I',1),
            reason='Declared overlay close barrier fixture')
        self.assertEqual(self.draw(),0);self.assertEqual(self.var('native_provider_calls'),0)
    def test_help_border_uses_all_hints_and_restores_caller_state(self):
        self.call('native_probe',0)
        self.h.load_ram(((0x6103e0+0x814*8,struct.pack('<hbBI',580,1,0,0)),))
        borders=[]
        self.h.stub(self.symbols['overlay_draw_direction_border'],
                    lambda ctx:borders.append([ctx.arg(i) for i in range(7)]) or 0,
                    label='Declared stock border argument observation; pixel proof executes original border')
        self.call('overlay_select_panel_font',7)
        addresses=((self.symbols['ov48u_panel_font'],4),(self.symbols['ov48b_palette'],0x68),
                   (self.symbols['ov48b_halfwords'],17))
        saved=[self.h.read(address,size) for address,size in addresses]
        for operation,right in ((7,3),(10,5)):
            self.assertEqual(self.call('native_probe',operation),1)
            self.assertEqual(borders[-1],[3,1,19,right,20,16,1])
            self.assertEqual(saved,[self.h.read(address,size) for address,size in addresses])
        _,raw=self.object();pointer=int.from_bytes(raw[12:16],'little')
        self.assertEqual(struct.unpack('<14H',self.h.read(pointer,28)),
                         (0xe120,0xf001,*map(ord,'SET  '),0xf000,*map(ord,'CANCEL')))
    def test_width_uses_the_same_font_and_is_independent_of_overlay_visibility(self):
        lists=self.h.read(0x184bcf8,20*8)
        for role,size in ((0,(30,30)),(1,(30,30)),(2,(21,24)),(3,(30,30)),(4,(30,36))):
            for sample,width in ((0,70),(1,65),(2,15)):
                self.assertEqual(self.call('native_probe',11,role,sample),width)
                self.assertEqual(self.configurations[-1],size)
        self.assertEqual(self.h.read(0x184bcf8,20*8),lists)
        self.assertEqual(self.var('native_provider_calls'),0)
        self.assertEqual(self.call('native_probe',11,5,0),0xffffffff)
    def test_whole_glyph_truncation_reports_and_fits_each_alignment(self):
        self.call('native_probe',0);self.call('native_probe',4,2)
        self.assertEqual(self.draw(),2);_,raw=self.object()
        pointer=int.from_bytes(raw[12:16],'little')
        self.assertEqual(self.h.read(pointer,18),b'W\0'*8+b'\0\0')
        self.assertEqual(self.call('x70_canvas_native_status'),1)
        self.assertEqual(self.draw(0),1)  # TITLE fits the complete nine glyphs.
        self.assertEqual(self.call('native_probe',3,1),2);_,raw=self.object()
        self.assertEqual(struct.unpack_from('<h',raw,0x30)[0],60)
        self.assertEqual(self.draw(1,600,225),2);_,raw=self.object()
        pointer=int.from_bytes(raw[12:16],'little')
        self.assertEqual(self.h.read(pointer,4),b'W\0\0\0')
        tail,_=self.object();self.assertEqual(self.draw(1,630,225),2)
        self.assertEqual(self.object()[0],tail)  # No whole W fits the last ten pixels.
        self.call('x70_canvas_clear_native_status',1)
        self.assertEqual(self.call('x70_canvas_native_status'),0)
    def test_overwide_help_flags_before_any_object_or_border_submission(self):
        self.call('native_probe',0)
        before=self.h.read(0x184bcf8,20*8)
        for operation in (12,17,25):
            self.assertEqual(self.call('native_probe',operation),0xfffffffe)
            self.assertEqual(self.call('x70_canvas_native_status'),2)
            self.assertEqual(self.h.read(0x184bcf8,20*8),before)
            executed=self.calls[-2]['executed']
            self.assertNotIn(self.symbols['overlay_draw_direction_border'],executed)
            self.assertNotIn(self.symbols['ov48b_draw_grid_text'],executed)
        self.call('x70_canvas_clear_native_status',2)
        self.assertEqual(self.call('x70_canvas_native_status'),0)

    def test_unavailable_font_width_and_draw_reject_before_font_calls(self):
        self.call('native_probe',0)
        self.h.write(self.symbols['ov48b_font_engine']+4,struct.pack('<I',0))
        before=self.h.read(0x184bcf8,20*8)
        self.assertEqual(self.call('native_probe',11,0,0),0xffffffff)
        self.assertNotIn(self.symbols['ov48b_configure_font'],self.calls[-1]['executed'])
        self.assertEqual(self.draw(),0xffffffff)
        self.assertNotIn(self.symbols['ov48b_configure_font'],self.calls[-1]['executed'])
        self.assertEqual(self.h.read(0x184bcf8,20*8),before)


if __name__=='__main__':unittest.main()
