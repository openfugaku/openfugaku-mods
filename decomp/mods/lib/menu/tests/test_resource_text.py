"""Native menu text contract; stock card/popup pixels use the render fixture."""
import struct
import unittest
from . import test_canvas_text as canvas_fixture

class ResourceTextTests(unittest.TestCase):
    setUpClass=classmethod(canvas_fixture.CanvasTextTests.setUpClass.__func__)
    def setUp(self):
        canvas_fixture.CanvasTextTests.setUp(self)
        # Declared stub boundary: the fixture font configuration/metrics
        # callbacks represent an initialized font engine, not unbooted RAM.
        self.h.write(self.symbols['ov48b_font_engine']+4,struct.pack('<I',1))
        # Explicit isolated stock catalog: original lookup functions execute.
        # Native pixel tests use the real initialized language catalog.
        catalog=self.h.alloc(0x9ea*8,data=bytes(0x9ea*8))
        self.h.data_override(0x1ca14a8,struct.pack('<I',catalog),
            'Declared isolated catalog pointer; original resource lookups, pixel proof uses stock initialized catalog')
        for rid,glyphs,advance in ((0x522,[0xf03d,73,83,79],340),
                                   (0x9e9,[0xf03d],120),(0x521,[0xf137,83],340),
                                   (0x87c,[0xf0c2],400)):
            text=self.h.alloc((len(glyphs)+1)*2,data=struct.pack('<'+str(len(glyphs)+1)+'H',*glyphs,0))
            metric=self.h.alloc(12,data=struct.pack('<I4h',text,100,100,0,0))
            self.h.write(catalog+rid*8,struct.pack('<hbBI',advance,1,0,metric))
        def metrics(ctx):
            raw=ctx.read(ctx.arg(0),258);glyphs=list(struct.unpack('<129H',raw));glyphs=glyphs[:glyphs.index(0)]
            cell=self.configurations[-1][0]
            width=sum(47 if 0xf000<=c<=0xfaff else cell if c==ord('W') else max(1,5*cell//30) for c in glyphs)
            ctx.write(ctx.arg(1),struct.pack('<3I',width,36,0));return 1
        self.h.unstub(self.symbols['ov48b_get_text_metrics'])
        self.h.stub(self.symbols['ov48b_get_text_metrics'],metrics,
            label='Declared scalable Latin metric boundary; native icon advance 47, W=cell width; pixel proof uses original engine')
    tearDown=canvas_fixture.CanvasTextTests.tearDown
    call=canvas_fixture.CanvasTextTests.call
    var=canvas_fixture.CanvasTextTests.var
    object=canvas_fixture.CanvasTextTests.object

    def prepare(self,bank=1):
        self.call('overlay_select_panel_font',bank)
        self.call('overlay_set_palette_components',0,255,0,0)
    def text(self,value):
        return self.h.alloc(len(value)+1,data=value+b'\0')
    def test_native_decode_uses_catalog_codepoints_and_rejects_bad_utf8(self):
        output=self.h.alloc(258)
        for data,want in [(b'WiW',[87,105,87]),('Café'.encode(),[67,97,102,233]),
                          ('\uf071/SOFT'.encode(),[0xf071,47,83,79,70,84])]:
            self.assertEqual(self.call('x70_text_encode_native',self.text(data),output,128),len(want))
            self.assertEqual(list(struct.unpack('<'+str(len(want)+1)+'H',self.h.read(output,2*(len(want)+1)))),want+[0])
        for data in (b'\xc0\xaf',b'\xed\xa0\x80',b'\xe0\x80\x80',b'\xf0\x9f\x98\x80',b'A\x1f'):
            self.assertEqual(self.call('x70_text_encode_native',self.text(data),output,128),0xffffffff)
        self.assertEqual(self.call('x70_text_encode_native',self.text(b'W'*33),output,32),0xfffffffe)
    def test_menu_font_and_native_text_keep_palette_pane_clip_and_bank(self):
        self.prepare(7)
        self.h.write(self.symbols['ov48b_halfwords']+12,struct.pack('<2H',17,9))
        self.call('ov48b_set_bounds',80,90,300,48)
        saved=self.h.read(self.symbols['ov48b_palette'],0x68)
        self.assertEqual(self.call('native_probe',19,100,96,0),65)
        pointer=int.from_bytes(self.h.read(0x184bcf8+7*8+4,4),'little');raw=self.h.read(pointer,212)
        self.assertEqual(raw[0x56],7)
        self.assertEqual(struct.unpack_from('<2H',raw,0x1c),(30,36))
        self.assertEqual(struct.unpack_from('<2h',raw,0x30),(117,105))
        self.assertEqual(struct.unpack_from('<4H',raw,0x34),(80,90,300,48))
        self.assertEqual(self.h.read(int.from_bytes(raw[12:16],'little'),8),b'W\0i\0W\0\0\0')
        # Only the pen x/y change; the palette's clip/flags/bank are restored.
        after=self.h.read(self.symbols['ov48b_palette'],0x68)
        self.assertEqual(after[4:0x48],saved[4:0x48])
        self.assertNotIn(self.symbols['overlay_draw_ascii_text'],self.calls[-1]['executed'])
    def test_separate_declared_icon_and_label_join_into_one_stock_run(self):
        self.prepare()
        resource=self.call('native_probe',24,0)
        self.assertEqual(self.h.read(resource+18,2),struct.pack('<h',2))
        self.call('x70_resources_tree_row_resource',6,5,resource,1)
        _,raw=self.object()
        self.assertEqual(struct.unpack_from('<2h',raw,0x30),(100,96))
        glyphs=int.from_bytes(raw[12:16],'little')
        self.assertEqual(self.h.read(glyphs,10),struct.pack('<5H',0xf03d,73,83,79,0))
        self.assertNotIn(self.symbols['overlay_draw_ascii_text'],self.calls[-1]['executed'])
    def test_joined_row_fits_the_latin_cell_and_keeps_native_icon_advance(self):
        self.prepare()
        # Stock icon stays 47: 47+12*24=335; the next cell gives 347.
        pointer=self.text(b'W'*12)
        self.assertEqual(self.call('x70_text_native_row',100,96,pointer,0xf03d,340),335)
        _,raw=self.object();self.assertEqual(struct.unpack_from('<2H',raw,0x1c),(24,36))
        self.assertEqual(struct.unpack_from('<I',raw,0x20)[0],48)
        self.assertEqual(struct.unpack_from('<2H',raw,0x18),(100,100))

    def test_bitmap_slot_and_joined_icon_use_the_same_fit(self):
        self.prepare()
        pointer=self.text(b'W'*12)
        joined=self.call('x70_text_native_row',100,96,pointer,0xf03d,340)
        _,joined_obj=self.object()
        self.assertEqual(self.call('x70_text_native_icon_advance'),47)
        separate=self.call('x70_text_native_row',147,96,pointer,0,340-47)
        _,separate_obj=self.object()
        self.assertEqual(separate,joined-47)
        self.assertEqual(joined_obj[0x1c:0x22],separate_obj[0x1c:0x22])
        self.assertEqual(struct.unpack_from('<h',separate_obj,0x30)[0],147)
        # The wider stock list budget fits a larger Latin cell.
        self.call('x70_text_native_row',100,96,pointer,0xf03d,400)
        _,list_obj=self.object();self.assertEqual(struct.unpack_from('<H',list_obj,0x1c)[0],29)

    def test_row_bitmap_uses_the_stock_badge_frame(self):
        self.prepare();draws=[]
        def draw(ctx):
            draws.append(struct.unpack_from('<hh4xHH',ctx.read(ctx.arg(0)+0x10,12)))
            return 0
        self.h.stub(self.symbols['overlay_draw_resource_item'],draw,
            label='Observe the stock bitmap item submitted in its checked row frame')
        self.call('x70_resource_row_icon',0xff0003e2,100,72)
        self.assertEqual(draws,[(100,72,48,48)])

    def test_standalone_row_prefix_keeps_the_stock_font_cell(self):
        self.prepare()
        self.call('x70_resource_row_icon',0x522,100,72)
        _,raw=self.object()
        self.assertEqual(struct.unpack_from('<2h',raw,0x30),(100,72))
        self.assertEqual(struct.unpack_from('<2H',raw,0x1c),(30,36))

    def test_uninitialized_font_refuses_native_calls_without_allocation(self):
        self.prepare()
        self.h.write(self.symbols['ov48b_font_engine']+4,struct.pack('<I',0))
        before=self.h.read(0x184bcf8,160)
        self.assertEqual(self.call('native_probe',23),0xffffffff)
        self.assertEqual(self.call('native_probe',19,100,96,0),0xffffffff)
        self.assertEqual(self.h.read(0x184bcf8,160),before)
        self.assertNotIn(self.symbols['ov48b_configure_font'],self.calls[-1]['executed'])

    def test_native_width_uses_menu_font_without_consuming_text_cache(self):
        before=self.h.read(self.symbols['ov48b_text_cache'],1)
        self.assertEqual(self.call('native_probe',23),65)
        self.assertEqual(self.configurations[-1],(30,36))
        self.assertEqual(self.h.read(self.symbols['ov48b_text_cache'],1),before)
    def test_native_palette_scaling_keeps_font_cells_and_scales_the_bitmap(self):
        self.prepare()
        self.call(0x19c9ef0,50,90)
        self.assertEqual(self.call('native_probe',19,100,96,0),32)
        _,raw=self.object()
        self.assertEqual(struct.unpack_from('<2H',raw,0x1c),(30,36))
        self.assertEqual(struct.unpack_from('<2H',raw,0x18),(50,90))

    def test_callback_bank_resolution_does_not_change_stock_flag_bit_6(self):
        self.prepare(11)
        state=self.call('native_probe',22)
        self.h.write(state,struct.pack('<I',1))
        for mode,flag,bank in ((1,0,11),(1,0x40,1),(0,0,1),(0,0x40,11)):
            self.call('ov48b_reset_object_banks')
            self.h.write(state+16,struct.pack('<I',mode))
            self.h.write(self.symbols['ov48b_palette']+0x11,bytes([flag]))
            self.assertEqual(self.call('native_probe',19,100,96,0),65)
            tail=int.from_bytes(self.h.read(0x184bcf8+bank*8+4,4),'little')
            self.assertNotEqual(tail,0)
            self.assertEqual(self.h.read(tail+0x56,1),bytes([bank]))
            self.assertEqual(self.h.read(self.symbols['ov48b_palette']+0x11,1),bytes([flag]))

    def test_alignment_uses_native_metrics_and_cache_exhaustion_is_explicit(self):
        self.prepare()
        for align,x in ((0,300),(1,235),(2,268)):
            self.assertEqual(self.call('native_probe',19,300,200,align),65)
            _,raw=self.object();self.assertEqual(struct.unpack_from('<h',raw,0x30)[0],x)
        self.h.write(self.symbols['ov48b_text_cache'],b'\x32')
        before=self.h.read(0x184bcf8,160)
        self.assertEqual(self.call('native_probe',19,300,200,0),0xfffffffe)
        self.assertEqual(self.h.read(0x184bcf8,160),before)
    def test_long_native_run_reserves_only_its_contiguous_cache_rows(self):
        self.prepare()
        data=b'W'*70;pointer=self.text(data)
        self.assertEqual(self.call('x70_text_native_current',100,96,pointer,0),70*30)
        _,raw=self.object();glyphs=int.from_bytes(raw[12:16],'little')
        self.assertEqual(self.h.read(glyphs,142),b'W\0'*70+b'\0\0')
        self.assertEqual(self.h.read(self.symbols['ov48b_text_cache'],1),b'\3')
        self.h.write(self.symbols['ov48b_text_cache'],b'\x30')
        before=self.h.read(0x184bcf8,160)
        self.assertEqual(self.call('x70_text_native_current',100,96,pointer,0),0xfffffffe)
        self.assertEqual(self.h.read(0x184bcf8,160),before)

    def test_popup_selection_changes_paint_but_not_font_or_text_width(self):
        self.prepare()
        # Exercise the owned row gate directly; selected state is already
        # expressed by stock's palette before that gate runs.
        widths=[]
        for color in (0x6c,0):
            self.call('overlay_set_palette_components',color,255,0,0)
            widths.append(self.call('x70_text_native_current',262,192,self.text(b'OFF'),0))
            _,raw=self.object();self.assertEqual(struct.unpack_from('<2H',raw,0x1c),(30,36))
        self.assertEqual(widths,[15,15])

if __name__=='__main__':unittest.main()
