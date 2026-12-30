"""Plate argument/state fixtures; canvas_plates_render.py compares stock pixels."""
import json
import struct
import unittest
from elftools.elf.elffile import ELFFile
if __package__:
    from . import test_overlay as base
else:
    from decomp.mods.lib.menu.tests import test_overlay as base

class PlateTests(unittest.TestCase):
    call = base.OverlayTests.call
    var = base.OverlayTests.var
    @classmethod
    def setUpClass(cls):
        cls.build=base.modtest.runtime(base.LIB/'tests/canvas-plates')
        cls.manifest=json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
    def setUp(self):
        base.OverlayTests.setUp(self)
        self.fills=[]
        self.h.stub(self.symbols['overlay_fill_pixel_rectangle'],
            lambda c:self.fills.append([c.arg(i) for i in range(7)]) or 0,
            label='Declared stock rectangle boundary; native fixture executes real fill/raster')
    def rectangle(self,role,rect):
        address=self.h.alloc(16,data=struct.pack('<4i',*rect))
        return self.call('x70_canvas_plate',role,address)
    def test_stock_roles_and_half_open_geometry(self):
        self.call('plate_probe',0)
        for role in range(5):self.assertEqual(self.rectangle(role,(10,20,30,40)),1)
        self.assertEqual(self.fills,[[10,20,39,59,1,0,76], [10,20,39,59,1,7,153],
            [10,20,39,59,1,7,229], [10,20,39,59,1,0,191], [10,20,39,59,1,0,127]])
    def test_overlay_scope_orders_later_raw_fills_and_restores_cache_state(self):
        self.call('plate_probe',0)
        self.call('plate_probe',3,3,0)
        palette=self.symbols['ov48b_palette']
        seen=[]
        self.h.unstub(self.symbols['overlay_fill_pixel_rectangle'])
        self.h.stub(self.symbols['overlay_fill_pixel_rectangle'],
            lambda c:seen.append((c.arg(5),c.arg(6),c.u32(palette+0x44))) or 0,
            label='Declared fill boundary; captures ordering scope, native fixture proves pixels')
        self.h.stub(self.symbols['overlay_draw_ascii_text'],0,label='Declared text raster; native checks visible text')
        original=self.h.read(palette+0x44,4)
        self.call('x70_menu_overlay_aux')
        self.assertEqual(seen,[(0,191,1),(7,255,1)])
        self.assertEqual(self.h.read(palette+0x44,4),original)

    def test_submission_gates_hidden_menu_close_and_invalid_emitter(self):
        self.assertEqual(self.call('plate_probe',5),0)
        self.assertEqual(self.var('plate_submit_calls'),0)
        self.call('plate_probe',0)
        self.h.write(base.ACTIVE,struct.pack('<I',1))
        self.assertEqual(self.call('plate_probe',5),0)
        self.h.write(base.ACTIVE,bytes(4))
        self.h.replace_payload(self.symbols['x70_menu_close_pending'],struct.pack('<I',1),
            reason='Declared menu-close barrier')
        self.assertEqual(self.call('plate_probe',5),0)
        self.assertEqual(self.var('plate_submit_calls'),0)
        self.h.replace_payload(self.symbols['x70_menu_close_pending'],bytes(4),reason='End close barrier')
        self.assertEqual(self.call('x70_canvas_internal_submit',0,0),0xffffffff)

    def test_submission_preserves_palette_pane_bank_and_callback_result(self):
        self.call('plate_probe',0)
        palette=self.symbols['ov48b_palette'];pane=self.symbols['ov48b_halfwords'];bank=self.symbols['ov48u_panel_font']
        self.call('overlay_select_panel_font',7)
        before=(self.h.read(palette,0x48),self.h.read(pane,17),self.h.read(bank,4))
        def packet(c):
            self.assertEqual(c.u32(bank),1)
            self.assertEqual(c.u32(palette+0x44),1)
            c.write(palette,bytes([0xa5])*0x48)
            c.write(pane,bytes([0x5a])*17)
            c.write(bank,struct.pack('<I',3))
            return 0
        self.h.stub(self.symbols['overlay_draw_canvas_packet'],packet,
            label='Declared packet raster; corrupts scratch presentation state to prove restoration')
        self.assertEqual(self.call('plate_probe',5),1)
        self.assertEqual(self.var('plate_submit_bank'),1)
        self.assertEqual(self.var('plate_submit_reuse'),1)
        self.assertEqual(before,(self.h.read(palette,0x48),self.h.read(pane,17),self.h.read(bank,4)))
        self.h.stub(self.symbols['submit_text'],17,label='Declared emitter result, native fixture executes stock text')
        self.assertEqual(self.call('plate_probe',5),17)

    def test_default_accent_is_real_stock_red_not_near_black(self):
        self.call('plate_probe',0)
        self.call('x70_menu_overlay_aux')
        self.assertEqual(self.fills[-1],[460,237,469,242,1,6,255])
        rgb=self.h.alloc(3,data=bytes(3))
        self.call('plate_probe',4,6,rgb) # real stock getter, no palette stub
        self.assertEqual(self.h.read(rgb,3),bytes((255,0,0)))
        self.call('plate_probe',4,0x39,rgb)
        self.assertEqual(self.h.read(rgb,3),bytes((26,26,26)))

    def test_clips_and_rejects_invalid_extents_without_posts(self):
        self.call('plate_probe',0);posts=len(self.posts)
        self.assertEqual(self.rectangle(0,(-10,-20,30,40)),1)
        self.assertEqual(self.fills[-1][:4],[0,0,19,19])
        self.assertEqual(self.rectangle(0,(630,470,30,40)),1)
        self.assertEqual(self.fills[-1][:4],[630,470,639,479])
        for role,rect,result in ((0,(640,0,20,20),0),(5,(0,0,10,10),0xffffffff),
            (0,(0,0,0,20),0xffffffff),(0,(0,0,0x7fffffff,20),0xffffffff)):
            self.assertEqual(self.rectangle(role,rect),result)
        self.assertEqual(len(self.posts),posts)
    def test_restores_bank_palette_pane_and_is_inert_at_close_barrier(self):
        self.assertEqual(self.rectangle(0,(10,20,30,40)),0)
        self.call('plate_probe',0)
        palette=self.symbols['ov48b_palette'];pane=self.symbols['ov48b_halfwords'];bank=self.symbols['ov48u_panel_font']
        self.h.write(pane,struct.pack('<8H',0,0,0,0,0,0,17,9)+b'\x01')
        self.call('overlay_select_panel_font',7)
        saved=(self.h.read(palette,0x68),self.h.read(pane,17),self.h.read(bank,4))
        self.assertEqual(self.rectangle(0,(10,20,30,40)),1)
        self.assertEqual(saved,(self.h.read(palette,0x68),self.h.read(pane,17),self.h.read(bank,4)))
        self.h.replace_payload(self.symbols['x70_menu_close_pending'],struct.pack('<I',1),
            reason='Declared menu-close barrier fixture')
        count=len(self.fills);posts=len(self.posts)
        self.assertEqual(self.rectangle(0,(10,20,30,40)),0)
        self.assertEqual((len(self.fills),len(self.posts)),(count,posts))

if __name__=='__main__':unittest.main(verbosity=2)
