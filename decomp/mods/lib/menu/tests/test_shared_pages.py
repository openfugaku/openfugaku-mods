"""Shared/contextual cards through real stock cursor/report routines.

Uses test_pages' declared DriverHarness boundaries and result recording.
Whole-board ADC/raster proof is shared_probe.py; no camera or USB.
"""
import json
from hashlib import sha256
from pathlib import Path
import unittest
from elftools.elf.elffile import ELFFile
from . import test_pages as base
LIB, modtest = base.LIB, base.modtest


class SharedPagesTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB/'tests/shared-probe')
        cls.manifest = json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols = {s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
    setUp=base.PagesTests.setUp
    tearDown=base.PagesTests.tearDown
    call=base.PagesTests.call
    put=base.PagesTests.put
    get=base.PagesTests.get
    var=base.PagesTests.var
    node=base.PagesTests.node
    event=base.PagesTests.event
    key=base.PagesTests.key

    def init(self):
        self.call('x70_menu_custom_set_init'); self.call('FM_SharedPages_testInit'); self.initialized=True
        self.assertEqual(self.var('x70_menu_status'),0)

    def open(self, context=1):
        if not self.initialized:self.init()
        self.put(0xc90900,0xa8e65c);self.put(0xc90908,context-1);self.put(0xc9090c,context-1)
        self.put(0xc90910,7);self.put(0xc90918,7);self.put(0xc9091c,7)
        self.put(0xc91c60,1);self.put(0xc91c68,1)
        self.put(0x18d0c98+0x44,0x4115) # explicit stock parent scene fixture
        self.key(1)
        self.assertEqual(self.get(0xc90900),self.node('shared_page'))
        self.assertEqual(self.call('x70_menu_page_context'),context)
        self.assertEqual(self.call('x70_menu_page_opener'),self.symbols[f'shared_open_{context}'])
        self.key(1,0x80)

    def assert_registered_declarations(self):
        declared=self.manifest['menu_settings']['items']
        reachable={self.symbols[item['name']] for item in declared
                   if self.call('x70_menu_item_node',self.symbols[item['name']])}
        count=self.var('x70_menu_item_count')
        owners=[self.get(self.symbols['x70_menu_items']+index*4) for index in range(count)]
        self.assertEqual(len(set(owners)),count)
        self.assertEqual(set(owners),reachable)
        return count

    def test_seven_openers_share_destination_and_keep_their_row_descriptors(self):
        self.init();self.assert_registered_declarations()
        page=self.node('shared_page')
        self.assertEqual([self.node(f'shared_open_{n}') for n in range(1,8)],[page]*7)
        rows=self.get(0xa8e65c+0x18)
        descriptors=[self.get(rows+index*8+4) for index in range(7)]
        self.assertEqual(len(set(descriptors)),7)
        self.assertNotIn(page,descriptors)
        for n,descriptor in enumerate(descriptors,1):
            self.assertEqual(self.get(descriptor+8),
                self.call('x70_menu_item_setting',self.symbols[f'shared_open_{n}']))
        for n in range(1,8):
            self.open(n)
            self.assertEqual(self.get(0xc90908),0)
            self.assertEqual(self.get(0xc9091c),2 if n==7 else 13)
            # Outside BACK, the same translate read retains stock's C1.
            self.assertEqual(self.call(0x1090a1c,0x11,0x28,0x27),0)
            images=(0xbe0a00,0xc9bef0,0xc9d5fc,0xd08358)
            before=[sha256(self.h.read(a,0x170c)).hexdigest() for a in images]
            selection=self.get(0xcc1968)
            self.event(0x11)
            self.assertEqual(self.get(0xc90900),0xa8e65c)
            self.assertEqual(self.get(0xc90908),n-1)
            self.assertEqual(self.get(0xcc1968),selection)
            self.assertEqual(before,[sha256(self.h.read(a,0x170c)).hexdigest() for a in images])
            regions=[(int(r['address'],16),int(r['address'],16)+r['size']) for r in self.manifest['regions']]
            for address,width,value,pc in self.results[-1]['stores']:
                if any(a<=pc<b for a,b in regions):
                    self.assertFalse(address<0xc91c6c and address+width>0xc90900,
                                     'mod return must not write the stock cursor')
                    self.assertFalse(address<0xcc196c and address+width>0xcc1968,
                                     'mod return must not write the stock selection cache')
            self.assertEqual(self.posts[-1],0x4115)
            self.assertEqual(self.call(0x1090a1c,0x11,0x28,0x27),0)
            self.assertEqual(self.call(0x108e1d0,0x27),0)

    def test_visibility_on_redraw_preserves_or_clamps_selection(self):
        self.open();self.event(4);self.event(4);self.event(4)
        self.assertEqual(self.get(0xc90908),3)
        self.key(1) # CLEAR SLOT hides eleven declarations; redraw refreshes.
        self.assertEqual(self.get(0xc9091c),2)
        self.assertEqual(self.get(0xc90908),1)
        children=self.get(self.node('shared_page')+24)
        self.assertEqual([self.get(children+i*8) for i in range(14)],list(range(13))+[0x7ffffffe])
        self.assertEqual([self.get(0xc90920+i*4) for i in range(13)],[0,0]+[3]*11)
        self.call('shared_empty_state',0)
        self.call('x70_menu_refresh')
        self.assertEqual(self.get(0xc9091c),13);self.assertEqual(self.get(0xc90908),1)

    def test_dynamic_catalog_last_entry_wrap_apply_and_context(self):
        self.open(3);self.event(4)
        self.call('shared_reset_choice_contexts')
        self.key(5)
        self.assertEqual(self.var('shared_choice_contexts'), 1 << 3,
                         'Opening a choice must retain its owning card context')
        self.assertEqual(self.get(0xc90900),self.node('shared_picker'))
        self.assertEqual(self.get(0xc90908),48);self.assertEqual(self.get(0xc90914),42)
        self.assertEqual(self.get(0xc9091c),48)
        self.assertEqual(self.call('x70_menu_page_context'),3)
        self.event(4);self.assertEqual(self.get(0xc90908),1)
        posts_before=len(self.posts)
        self.assertEqual(self.key(1),(0,1))
        self.assertEqual(len(self.posts),posts_before, 'Apply must not redraw the departing popup')
        id=self.get(self.node('shared_picker')+8)
        self.call(0x1082800,id,0)
        self.assertEqual(self.var('shared_applies'),0)
        self.call(0x1086a88,0x11,self.get(self.node('shared_picker')),0x1f,id)
        self.assertEqual(self.get(self.symbols['shared_current']+3*4),0)
        self.assertEqual(self.get(self.symbols['shared_current']+1*4),47)
        self.assertEqual(self.var('shared_applies'),1)
        self.event(0x11);self.assertEqual(self.get(0xc90908),1)
        packet=self.h.alloc(16,data=b'\xe9\x41\x5b\x00'+bytes(12))
        self.h.stub(0x10dfb84,
            lambda c:self.posts.append(int.from_bytes(c.read(c.arg(0),2),'little')) or 0,
            label='declared asynchronous UI packet queue; preserve native redraw sequence')
        self.call('x70_menu_cards_request')
        self.assertEqual(self.commands[-1],0x410)
        self.assertEqual(self.h.read(packet,3),b'\xe9\x41\x5b')
        if 'x70_menu_popup_return' in self.symbols:  # the shared build may not link menu/input.c's state
            self.assertEqual(self.var('x70_menu_popup_return'),0)
        next_packet=self.h.alloc(16,data=b'\xe9\x41\x5c\x00'+bytes(12))
        self.call(0x10dfb84,next_packet)
        self.assertEqual(self.posts[-1],0x41e9)
        self.assertEqual(self.h.read(next_packet,3),b'\xe9\x41\x5c')
        # Actual LEFT selects the parent card's stock command. Completion
        # packets remain unchanged; no one promotes 41e9 to a card packet.
        self.key(5)
        self.assertEqual(self.get(0xc90900),self.node('shared_picker'))
        self.assertEqual(self.key(9),(0,9))
        self.event(0x11)
        if 'x70_menu_popup_return' in self.symbols: self.assertEqual(self.var('x70_menu_popup_return'),0)
        self.call('x70_menu_cards_request')
        self.assertEqual(self.commands[-1],0x410)
        if 'x70_menu_popup_return' in self.symbols: self.assertEqual(self.var('x70_menu_popup_return'),0)
        self.call(0x10dfb84,next_packet)
        self.assertEqual(self.posts[-1],0x41e9)

    def test_shared_opener_refuses_ancestor_cycle(self):
        self.init()
        self.h.data_override(0xa8e65c+20,self.node('shared_page').to_bytes(4,'little'),
            reason='Declared opener whose ancestor is its shared target; descent must refuse the cycle')
        self.put(0xc90900,0xa8e65c);self.put(0xc90908,0);self.put(0xc91c68,1)
        self.key(1)
        self.assertEqual(self.get(0xc90900),0xa8e65c)
        self.assertEqual(self.var('x70_menu_status'),16)

    def test_card_title_retains_opener_when_back_advances_cursor_during_render(self):
        self.open(3)
        page = self.node('shared_page')
        titles = []

        def stock_render(ctx):
            self.assertEqual(ctx.arg(0), self.get(page))
            # The stock raster call can yield to the input task. BACK has
            # restored the parent cursor when this in-flight draw resumes.
            self.put(0xc90900, 0xa8e65c)
            return 0

        self.h.stub(self.symbols['overlay_render_menu_item_variant_with_primary_state'], stock_render,
                    label='declared raster/task boundary; parent cursor after concurrent native BACK')
        for name in ('overlay_fill_grid_palette_box', 'overlay_select_panel_font',
                     'overlay_apply_grid_palette', 'overlay_draw_resource_border'):
            self.h.stub(self.symbols[name], 0, label='declared native card chrome raster boundary')
        self.h.stub(self.symbols['x70_text_native_current'],
                    lambda ctx: titles.append(ctx.read(ctx.arg(2), 64).split(b'\0')[0]) or 0,
                    label='declared native title text-object boundary')
        self.call('x70_menu_card_render', self.get(page), 0)
        self.assertEqual(titles, [b'C3 BLUE SKY'])
        self.assertEqual(self.get(0xc90900), 0xa8e65c)
        self.assertEqual(self.call('x70_menu_page_opener'), 0,
                         'The completed draw must restore the caller context')

    def test_native_values_have_no_event_or_page_late_painter(self):
        self.open()
        page=self.node('shared_page')
        row=self.node('shared_dr')
        self.assertEqual(self.call('x70_menu_cards_value_resource',self.get(page),self.get(row+8),0,0),0x545)
        self.assertEqual(self.get(self.get(row+0x1c)),0)
        events=[]
        self.h.stub(self.symbols['overlay_draw_ascii_text'],lambda c:events.append(('text',)) or 0,
                    label='declared ASCII draw observer; native raster is a whole-board check')
        self.h.stub(self.symbols['overlay_draw_active_aux_text'],lambda c:events.append(('aux',)) or 0,
                    label='declared stock auxiliary draw boundary')
        self.call('x70_menu_overlay_aux')
        self.assertEqual(events,[('aux',)])
        self.assertNotIn('shared_final_draws',self.symbols)
        self.assertNotIn('x70_menu_text',self.symbols)
        self.assertEqual(self.var('shared_style_calls'),0)
        self.event(4);self.key(5) # Native CHOOSE popup has no late painter.
        self.assertEqual(self.get(0xc90900),self.node('shared_picker'))
        events.clear()
        self.call('x70_menu_overlay_aux')
        self.assertEqual(events,[('aux',)])
        self.assertEqual(self.var('shared_style_calls'),0)
        self.event(0x11);self.event(0x11) # Return to the native EDIT/SAVE labels.
        events.clear()
        self.call('x70_menu_overlay_aux')
        self.assertEqual(events,[('aux',)])
        self.assertEqual(self.var('shared_style_calls'),0)


if __name__=='__main__':unittest.main()
