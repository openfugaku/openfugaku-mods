"""Native redraw request/value ABI check; raster proof is card_redraw_render.py.

Uses test_pages' declared packet/queue boundaries. Stock settings, reports,
cursor recovery and selection switch execute through DriverHarness.
"""
import json
import os
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile
import pytest
from tools.sd_v2_build import SettingsCodecsRequest
from . import test_pages as base
from .conformance import checks
from .conformance.compiler_layout import compile_layout
from .conformance.checks import RANGES, forbidden_card_reads


@pytest.mark.ninja_build(SettingsCodecsRequest())
class CardRedrawTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        supplied = os.environ.get('X70_CARD_REDRAW_BUILD')
        cls.build = Path(supplied) if supplied else base.modtest.runtime(base.LIB/'tests/card-redraw')
        cls.manifest = json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols = {s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        layout_parent = Path(supplied).parent if supplied else base.LIB/'out/tests'
        cls.layout = compile_layout(base.ROOT, layout_parent/'layout')['layout']
        checks.configure(cls.layout)

    setUp = base.PagesTests.setUp
    call = base.PagesTests.call
    put = base.PagesTests.put
    get = base.PagesTests.get
    node = base.PagesTests.node
    key = base.PagesTests.key
    resource_text = base.PagesTests.resource_text

    def open_card(self):
        for init in self.manifest['inits']:
            if init['stage']=='early':self.call(int(init['address'],16))
        self.put(0xc91c68,1)
        self.put(0xc90900,0xa8e65c)
        self.assertEqual(self.call('x70_menu_internal_prepare_open',self.symbols['cr_open']),1)
        page = self.node('cr_card')
        self.put(0xc90900,page)
        return page

    TABBED_ROOTS = (1, 0x37, 0x38, 0x49, 0x82)

    def stock_ancestor(self, node):
        """The first tabbed stock list above node, read from the real tree."""
        while node:
            if self.get(node) in self.TABBED_ROOTS:
                return self.get(node)
            node = self.get(node + 0x14)
        self.fail('card has no tabbed stock ancestor')

    def test_card_background_uses_stock_ancestor_and_restores_query_context(self):
        page = self.open_card()
        self.h.stub(self.symbols['dispatch_current_task'], 0x21,
                    label='declared UILIB task identity for synchronous render query')
        self.assertEqual(self.call('cr_parent_probe'), 0)
        drawn = []
        self.h.stub(self.symbols['overlay_draw_selection_tree'],
                    lambda c: drawn.append((c.arg(0), c.arg(1), self.get(self.symbols['selection_tree_node']))) or 0,
                    label='declared stock raster boundary; record the row-query scope')
        root = self.stock_ancestor(page)
        leased = self.get(page)
        ancestor = self.get(self.symbols['menu_tree_roots'] + root * 4)
        self.assertNotEqual(ancestor, 0)
        # Stock's switch sends the card's leased root to SET-UP (0x49); the
        # resolver must name the list the card was opened from instead.
        for cursor in (page, self.node('cr_value')):
            self.put(0xc90900, cursor)
            before = self.h.read(0xc90900, 0x136c)
            self.call('x70_menu_card_parent_tree', leased, 5)
            self.assertEqual(self.get(self.symbols['cr_parent_event']), root)
            self.assertEqual(drawn[-1], (root, 5, ancestor))
            self.assertEqual(self.h.read(0xc90900, 0x136c), before)
            self.assertEqual(self.call('x70_menu_list_node'), cursor)
        # Ordinary rendering and stock roots keep the supplied root even if
        # a card is active: only a leased root's parent pass is remapped.
        self.call('x70_menu_card_parent_tree', leased, 0)
        self.assertEqual(self.get(self.symbols['cr_parent_event']), leased)
        for stock in (0x49, 0x14):
            self.call('x70_menu_card_parent_tree', stock, 5)
            self.assertEqual(self.get(self.symbols['cr_parent_event']), stock)

    def test_queries_outside_render_do_not_enter_the_task_dispatcher(self):
        self.open_card()
        self.h.stub(self.symbols['dispatch_current_task'],
                    lambda c: self.fail('No render scope: return the cursor without an OS query'),
                    label='declared forbidden OS boundary outside the render scope')
        self.assertEqual(self.call('x70_menu_list_node'), self.node('cr_card'))

    def test_parent_pass_keeps_stock_mode(self):
        # Only the root is resolved; the background pass keeps stock's mode
        # (the saved, dimmed report of the list under the popout).
        page = self.open_card()
        self.h.stub(self.symbols['dispatch_current_task'], 0x21,
                    label='declared UILIB task identity for synchronous render query')
        self.assertEqual(self.call('cr_parent_probe'), 0)
        self.h.stub(self.symbols['overlay_draw_selection_tree'], 0,
                    label='declared stock raster boundary')
        root = self.stock_ancestor(page)
        for mode in (5, 6):
            self.call('x70_menu_card_parent_tree', self.get(page), mode)
            self.assertEqual(self.get(self.symbols['cr_parent_event']), root)
            self.assertEqual(self.get(self.symbols['cr_parent_mode']), mode)

    def test_selection_panel_has_one_owner_and_ordered_callbacks(self):
        self.open_card()
        # The linked manifest must contain only lib/menu's hook at this seam.
        words = [w for w in self.manifest['words'] if int(w['address'], 16) == 0x19ff154]
        self.assertEqual(len(words), 1, words)
        self.assertEqual(self.call('cr_seam_probe'), 0)
        draws = []
        self.h.stub(self.symbols['overlay_draw_selection_tree'],
                    lambda c: draws.append((c.arg(0), c.arg(1))) or 0,
                    label='declared stock raster boundary; preserve resolver order')
        self.call('x70_menu_card_parent_tree', 0x49, 0)
        # Resolvers run in order and the background is drawn once; the
        # list observers (after_stock) do not run for this background pass.
        self.assertEqual(draws, [(0x4b, 0)])
        self.assertEqual(self.get(self.symbols['cr_seam_trace']), 12)
        self.assertEqual(self.get(self.symbols['cr_seam_stock']), 0)

    def test_action_and_api_request_stock_selection_without_moving_cursor(self):
        page = self.open_card()
        value_node = self.node('cr_value')
        args = self.get(page),self.get(value_node+8),0,0
        resource = self.call('x70_menu_cards_value_resource',*args)
        self.assertEqual(self.resource_text(resource),b'FIRST VALUE')
        cursor = lambda: tuple(self.get(a) for a in (0xc90900,0xc90908,0xc9090c))
        before = cursor()
        self.h.board.native.memory_watch_begin(RANGES,limit=100_000)
        try:
            self.assertEqual(self.key(5),(1,5))
            self.assertEqual(self.get(self.symbols['cr_activations']),1)
            self.assertEqual(self.commands[-1],0x410)
            self.assertEqual(self.posts[-1],0x4188)
            self.assertEqual(cursor(),before)
            self.assertEqual(self.call('x70_menu_cards_value_resource',*args),resource)
            self.assertEqual(self.resource_text(resource),b'SECOND VALUE')
            self.key(5,0x40);self.key(5,0x80)
            self.assertEqual(self.get(self.symbols['cr_activations']),1)
            # The real scene getter reads this stock overlay command field.
            self.put(0x18d0c98+0x44,0x4188)
            redraw=[]
            self.h.stub(0x106b43c,lambda ctx: redraw.append((ctx.arg(0),ctx.arg(1))) or 0,
                        label='declared immediate stock record notifier queue')
            self.call('cr_refresh')
            self.assertEqual(redraw,[(0x410,0)])
            self.assertEqual(cursor(),before)
            self.assertEqual(self.call('x70_menu_cards_value_resource',*args),resource)
            self.assertEqual(self.resource_text(resource),b'FIRST VALUE')
            self.assertEqual(self.get(self.get(value_node+0x1c)),0)
            probe = self.h.board.native.memory_watch_state()
            self.results[-1]['custom_slot_probe'] = probe
            self.assertIsNone(probe['violation'])
            self.assertEqual(forbidden_card_reads(probe,True),[])
        finally:self.h.board.native.memory_watch_end()

    def test_native_caption_aligns_text_and_delegates_stock_bitmap_popup(self):
        page = self.open_card()
        setting = self.get(self.node('cr_value')+8)
        resource = self.call('x70_menu_cards_value_resource',self.get(page),setting,0,0)
        request = self.h.alloc(64,data=struct.pack('<16I',self.get(page),setting,0,
            0,0,0,0,0,5,7,4,0,resource,1,0,1))
        palette = self.symbols['ov48b_palette']
        halfwords = self.symbols['ov48b_halfwords']
        self.h.write(palette,bytes(range(0x48)))
        self.h.write(halfwords+12,struct.pack('<2H',120,240))
        saved = self.h.read(palette,0x48)
        paints=[];delegates=[]
        def paint(ctx):
            paints.append(dict(x=ctx.arg(0),y=ctx.arg(1),extent=ctx.arg(2),
                text=ctx.read(ctx.arg(3),64).split(b'\0')[0].decode(),align=ctx.arg(4)))
            return 64
        self.h.stub(self.symbols['x70_text_native_box_current'],paint,
                    label='declared native text-object boundary; retain box alignment and extent')
        font=self.symbols['ov48u_panel_font']
        font_before=self.get(font)
        fonts=[];palette_calls=[];fills=[]
        def select_font(ctx):
            value=ctx.arg(0);fonts.append(value)
            self.put(font,value)
            return 0
        def set_palette(ctx):
            values=tuple(ctx.arg(i) for i in range(4));palette_calls.append(values)
            state=bytearray(self.h.read(palette,0x48))
            state[0x14:0x18]=bytes(values)
            state[0x18:0x1c]=bytes(values)
            self.h.write(palette,state)
            return 0
        self.h.stub(self.symbols['overlay_select_panel_font'],select_font,
                    label='declared panel-font selection boundary')
        self.h.stub(self.symbols['overlay_set_palette_components'],set_palette,
                    label='declared palette mutation boundary')
        self.h.stub(self.symbols['overlay_fill_grid_rectangle'],
                    lambda ctx:fills.append(tuple(ctx.arg(i) for i in range(6))) or 0,
                    label='declared native backing raster boundary')
        self.h.stub(self.symbols['overlay_draw_selection_caption'],
                    lambda ctx: delegates.append(ctx.arg(0)) or 29,
                    label='declared stock caption pass-through boundary')
        self.assertEqual(self.call('x70_menu_cards_value_caption',request),1)
        self.assertEqual(paints,[dict(x=460,y=144,extent=120,text='FIRST VALUE',align=1)])
        self.assertEqual(fonts,[0x10,font_before])
        self.assertEqual(palette_calls,[(0x1c,0xcc,0x6d,0xcc)])
        self.assertEqual(fills[0][:5],(0x18,0x1e,7,1,2))
        self.assertNotEqual(fills[0][5],0)
        self.assertEqual(self.h.read(palette,0x48),saved)
        self.assertEqual(self.h.read(halfwords+12,4),struct.pack('<2H',120,240))
        self.assertEqual(delegates,[])
        # Numeric bitmap values retain stock geometry; unowned tree indices
        # and covered card rows retain the original caption callback too.
        self.put(request+0x30,0x523)
        self.assertEqual(self.call('x70_menu_cards_value_caption',request),29)
        self.put(request+0x30,resource);self.put(request,0x7a)
        self.assertEqual(self.call('x70_menu_cards_value_caption',request),29)
        self.put(request,self.get(page));self.put(0xc90900,self.node('cr_value'))
        self.assertEqual(self.call('x70_menu_cards_value_caption',request),29)
        self.assertEqual(delegates,[request]*3)
        self.assertEqual(len(paints),1)


if __name__=='__main__':unittest.main()
