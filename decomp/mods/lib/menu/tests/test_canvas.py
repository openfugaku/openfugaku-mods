"""Candidate canvas adapters in DriverHarness. Raster/object append and
async queue boundaries are declared; canvas_render.py executes stock pixels.
No camera or emulator-model substitutions.
"""
import json
import struct
import unittest
from elftools.elf.elffile import ELFFile
if __package__:
    from . import test_overlay as base
else:
    from decomp.mods.lib.menu.tests import test_overlay as base
LIB, CURSOR, ACTIVE, modtest = base.LIB, base.CURSOR, base.ACTIVE, base.modtest

class CanvasTests(unittest.TestCase):
    var, key = base.OverlayTests.var, base.OverlayTests.key
    @classmethod
    def setUpClass(cls):
        cls.build=modtest.runtime(LIB/'tests/canvas-probe')
        cls.manifest=json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def call(self,name,*args):
        result=self.h.call(self.symbols.get(name,name),args,max_instructions=1_000_000)
        self.results.append(result)
        self.assertTrue(result['returned'],result.get('failure'))
        return result['return_value']
    def put(self,address,value):self.h.write(address,struct.pack('<I',value))
    def option(self,name,value):
        self.h.replace_payload(self.symbols[name],struct.pack('<I',value),
            reason='Declared canvas fixture UI option')
    def setUp(self):
        self.results=[]
        base.OverlayTests.setUp(self)
        self.call('cp_theme_init')
        self.h.stub(self.symbols['x70_menu_cards_request'],lambda c:self.posts.append(0x816) or 0,
            label='declared stock card scene request queue; native test executes task')
        self.raster=[];self.object_count=0
        self.object_arena=self.h.alloc(128*0xd4,data=bytes(128*0xd4))
        def append(c,kind):
            bank=c.u32(self.symbols['ov48u_panel_font'])
            slot=self.symbols['ov48b_object_lists']+bank*8
            previous=c.u32(slot+4)
            obj=self.object_arena+self.object_count*0xd4;self.object_count+=1
            c.write(obj,bytes(0xd4))
            if previous:c.write(previous,struct.pack('<I',obj))
            else:c.write(slot,struct.pack('<I',obj))
            c.write(slot+4,struct.pack('<I',obj))
            palette=c.read(self.symbols['ov48b_palette'],0x48)
            halfwords=struct.unpack('<8H',c.read(self.symbols['ov48b_halfwords'],16))
            self.raster.append(dict(kind=kind,args=[c.arg(i) for i in range(7 if kind=='fill' else 1)],
                bounds=struct.unpack('<4H',palette[0x3a:0x42]),origin=halfwords[6:8],
                scope=c.u32(self.symbols['cp_scope']),object=obj))
            # Stock resource creation consumes its clip. The next operation
            # must install it again rather than inherit our fixture state.
            c.write(self.symbols['ov48b_palette']+0x3a,bytes(8))
            return 0
        self.h.stub(self.symbols['overlay_fill_pixel_rectangle'],lambda c:append(c,'fill'),
            label='declared stock raster constructor boundary; records clip/origin and appends one scratch object')
        self.h.stub(self.symbols['overlay_draw_ascii_text'],lambda c:append(c,'text'),
            label='declared stock ASCII raster boundary; appends one scratch object, native test executes font')
        self.put(CURSOR,0xa9cc2c)

    def live(self):
        self.assertEqual(self.call('x70_canvas_open_overlay',self.symbols['cp_live'],self.symbols['cp_bottom_body']),0)
    def card(self):
        self.assertEqual(self.call('x70_canvas_open_card',self.symbols['cp_graph'],self.symbols['cp_card'],self.symbols['cp_card_body']),0)
        node=self.call('x70_menu_item_node',self.symbols['cp_card'])
        self.put(CURSOR,node);self.put(ACTIVE,1)
        return node

    def test_live_draw_is_bounded_and_restores_palette_pane_and_theme_scope(self):
        self.live()
        self.h.write(self.symbols['ov48b_halfwords'],struct.pack('<8H',0,0,0,0,0,0,17,9)+b'\x01')
        palette=self.h.read(self.symbols['ov48b_palette'],0x48)
        halfwords=self.h.read(self.symbols['ov48b_halfwords'],17)
        bank=self.h.read(self.symbols['ov48u_panel_font'],4)
        self.call('x70_menu_overlay_aux')
        self.assertEqual([r['kind'] for r in self.raster],['fill','fill'])
        self.assertEqual(self.raster[0]['args'][:4],[240,240,399,359])
        self.assertTrue(all(r['bounds']==(257,249,160,120) and r['origin']==(17,9) and r['scope']==1 for r in self.raster))
        self.assertEqual(self.h.read(self.symbols['ov48b_palette'],0x48),palette)
        self.assertEqual(self.h.read(self.symbols['ov48b_halfwords'],17),halfwords)
        self.assertEqual(self.h.read(self.symbols['ov48u_panel_font'],4),bank)
        self.assertEqual(self.var('cp_scope'),0);self.assertEqual(self.var('cp_scope_calls'),2)
        self.assertTrue(all(self.h.read(r['object']+0x3c,4)==bytes(4) for r in self.raster))
        self.assertEqual(self.call('x70_canvas_fill',self.var('cp_last_context'),0,0,1,1,0,255),0xffffffff)

    def test_card_draw_follows_pane_and_suspends_for_a_popup(self):
        node=self.card()
        self.call('x70_canvas_card_draw',self.symbols['cp_card'])
        self.assertEqual(self.var('cp_host'),1)
        self.assertTrue(all(self.h.read(r['object']+0x3c,4)==struct.pack('<I',1) for r in self.raster))
        draws=self.var('cp_draws')
        self.put(CURSOR,self.call('x70_menu_item_node',self.symbols['cp_legend']))
        self.call('x70_canvas_card_draw',self.symbols['cp_card'])
        self.assertEqual(self.var('cp_draws'),draws)
        self.put(CURSOR,node)
        self.call('x70_canvas_card_draw',self.symbols['cp_card'])
        self.assertEqual(self.var('cp_draws'),draws+1)

    def test_live_directions_repeat_but_release_and_ok_repeat_do_not_edit(self):
        self.live()
        for phase in (0,0x40,0x40):self.assertEqual(self.key(2,phase),(1,2))
        self.assertEqual(self.var('cp_keys'),3)
        self.assertEqual(self.key(2,0x80),(1,2));self.assertEqual(self.var('cp_keys'),3)
        self.assertEqual(self.key(1),(0,1));self.assertEqual(self.key(1,0x40),(0,1))
        self.assertEqual(self.var('cp_keys'),3)
        self.assertEqual(self.key(0x31),(0,0x31));self.assertEqual(self.key(0x31,0x80),(0,0x31))

    def test_close_during_a_held_key_leaves_no_draw_or_release_callback(self):
        self.live();self.assertEqual(self.key(2),(1,2));self.call('x70_canvas_close')
        self.assertEqual(self.call('x70_canvas_active'),0)
        self.assertEqual(self.key(2,0x40),(1,2));self.assertEqual(self.key(2,0x80),(1,2))
        self.assertEqual(self.var('cp_keys'),1)
        self.call('x70_menu_overlay_aux');self.assertEqual(self.var('cp_draws'),0)

    def test_card_rewrite_preserves_repeats_and_release_after_detach(self):
        self.card();self.option('cp_mode',1)
        self.assertEqual(self.key(5),(0,4))
        self.assertEqual(self.call('x70_canvas_active'),0)
        self.assertEqual(self.key(5,0x40),(0,4));self.assertEqual(self.key(5,0x80),(0,4))
        self.assertEqual(self.var('cp_keys'),1)

    def test_real_menu_suspends_live_canvas_and_input(self):
        self.live();self.put(ACTIVE,1)
        self.call('x70_menu_overlay_aux');self.assertEqual(self.var('cp_draws'),0)
        self.assertEqual(self.key(0x31),(0,0x31));self.assertEqual(self.var('cp_keys'),0)

    def test_geometry_validation_preserves_existing_owner(self):
        self.assertEqual(self.call('x70_canvas_open_overlay',0,self.symbols['cp_bottom_body']),0xffffffff)
        self.live()
        invalid=self.h.alloc(32,data=struct.pack('<4i4I',0,0,641,1,0,0,self.symbols['x70_canvas_card_draw'],0))
        self.assertEqual(self.call('x70_canvas_open_overlay',invalid,self.symbols['cp_bottom_body']),0xffffffff)
        full=self.h.alloc(16,data=struct.pack('<4i',0,0,640,480))
        self.assertEqual(self.call('x70_canvas_open_overlay',self.symbols['cp_live'],full),0xffffffff)
        self.assertEqual(self.call('x70_canvas_open_card',self.symbols['cp_graph'],self.symbols['cp_action'],self.symbols['cp_card_body']),0xffffffff)
        self.assertEqual(self.call('x70_canvas_active'),1)

    def test_leave_uses_stock_teardown_queue_and_disables_card_draw(self):
        self.card();requests=[]
        self.h.stub(self.symbols['x70_menu_close'],lambda c:requests.append(1) or 0,
            label='declared existing stock teardown queue; native case executes real key pairs')
        self.assertEqual(self.call('x70_canvas_leave'),0);self.assertEqual(requests,[1])
        self.call('x70_canvas_card_draw',self.symbols['cp_card']);self.assertEqual(self.var('cp_draws'),0)

    def test_activate_keeps_held_stock_back_and_posts_no_close_redraw(self):
        self.put(CURSOR,0xa9cc2c)
        self.put(CURSOR+8,next(row for row in range(64)
            if self.call('x70_menu_row_item',0xa9cc2c,row)==self.symbols['cp_action']))
        self.put(ACTIVE,1)
        before=len(self.posts)
        self.assertEqual(self.key(5),(0,9));self.assertEqual(len(self.posts),before)
        self.call('x70_canvas_redraw');self.assertEqual(len(self.posts),before)
        self.put(ACTIVE,0)
        for phase in (0x40,0x40,0x80):self.assertEqual(self.key(5,phase),(0,9))
        self.assertEqual(self.var('cp_keys'),0)
        self.call('x70_menu_overlay_aux');self.assertEqual(self.var('cp_draws'),1)

    def test_passed_direction_stream_does_not_become_fresh_edits(self):
        self.live();self.option('cp_mode',3)
        self.assertEqual(self.key(3),(0,3));self.option('cp_mode',0)
        self.assertEqual(self.key(3,0x40),(0,3));self.assertEqual(self.key(3,0x80),(0,3))
        self.assertEqual(self.var('cp_keys'),1)
        self.assertEqual(self.key(3),(1,3));self.assertEqual(self.var('cp_keys'),2)

    def test_changed_and_close_do_not_post_during_stock_teardown(self):
        self.live();before=len(self.posts)
        self.option('x70_menu_close_pending',1)
        self.call('x70_canvas_redraw');self.call('x70_canvas_close')
        self.assertEqual(len(self.posts),before)
        self.call('x70_menu_overlay_aux');self.assertEqual(self.var('cp_draws'),0)

    def test_rect_budget_leaves_stock_bank_capacity_and_balances_scope(self):
        self.live();self.option('cp_mode',4)
        self.call('x70_menu_overlay_aux')
        self.assertEqual(len(self.raster),80)
        self.assertEqual(self.var('cp_budget_result'),0xffffffff)
        self.assertEqual(self.var('cp_scope'),0)

    def test_live_host_keeps_hide_info_option(self):
        data=bytearray(self.h.read(self.symbols['cp_live'],32));struct.pack_into('<I',data,16,1)
        declaration=self.h.alloc(32,data=data)
        self.assertEqual(self.call('x70_canvas_open_overlay',declaration,self.symbols['cp_bottom_body']),0)
        self.assertEqual(self.var('x70_menu_overlay_flags'),1)

    def test_changed_notifications_coalesce_until_a_host_draw(self):
        self.live();before=len(self.posts)
        self.call('x70_canvas_redraw');self.call('x70_canvas_redraw')
        self.assertEqual(len(self.posts),before)
        self.call('x70_menu_overlay_aux')
        self.call('x70_canvas_redraw');self.assertEqual(len(self.posts),before+1)

if __name__=='__main__':unittest.main(verbosity=2)
