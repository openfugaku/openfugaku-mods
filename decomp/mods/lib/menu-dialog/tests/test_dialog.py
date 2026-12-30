"""FirmwareHarness API/ABI tests. Full stock rendering/ADC integration is native_card_render.py.

Explicit synthetic menu cursor; verified mod payload and words. Redraw is
stubbed; the scope/copy and button-ABI tests declare renderer/primitive-boundary
stubs. Actual graphics execute in the separate RustBoard scenario.
"""
from pathlib import Path
from hashlib import sha256
import json
import struct
import unittest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests import shared_words
from tools.emulator.prepare.core_devices import system_timers
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from fujimod.emulator.registers import GENERAL, NAMES
from elftools.elf.elffile import ELFFile

CALLEE_SAVED = tuple(name for name, register in NAMES.items() if register in GENERAL[4:12])

class DialogTests(unittest.TestCase):
    BUILD_SOURCES = (LIB/'tests/dialog-probe',)

    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(cls.BUILD_SOURCES[-1])
        cls.manifest = json.loads((cls.build/'manifest.json').read_text())
        cls.symbols = {s['name']: int(s['address'], 16) for s in cls.manifest['symbols']}
        with (cls.build/'mods.elf').open('rb') as stream:
            symbols = list(ELFFile(stream).get_section_by_name('.symtab').iter_symbols())
            cls.locals = {s.name: s['st_value'] for s in symbols}
            source = None
            for symbol in symbols:
                if symbol['st_info']['type'] == 'STT_FILE':
                    source = symbol.name
                elif source == 'dialog.c' and symbol.name == 'drawing':
                    cls.locals['drawing'] = symbol['st_value']
                    break

    def setUp(self):
        m = self.manifest
        payloads = []
        for r in m['regions']:
            data = (self.build/r['file']).read_bytes()
            self.assertEqual(sha256(data).hexdigest(), r['sha256'])
            payloads.append((int(r['address'], 16), data))
        self.h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0','section4','section5','overlay48'),
            ram_fixture=((0xc90900, bytes(0x136c)),), payloads=payloads,
            patches=shared_words.patches(m['words'], ('kernel0','section4','section5','overlay48')),
            fetch_guard=True)
        self.h.attach(system_timers())
        # redraw is asynchronous on a camera; native API tests only record it.
        self.posts=[]
        self.native_posts=[]
        self.h.stub(0x10dfea4,lambda ctx:self.posts.append(ctx.arg(0)) or 0,
                    label='declared asynchronous redraw queue')
        self.h.stub(0x106b43c,lambda ctx:self.native_posts.append((ctx.arg(0),ctx.arg(1))) or 0,
                    label='declared stock RESET request queue; real transport in RustBoard')
        self.cursor = self.h.alloc(0x24, data=bytes(0x24))
        self.h.write(0xc90900, struct.pack('<I',self.cursor))
        self.h.write(0xc91c68,struct.pack('<I',1))
        self.initial_cursor = self.h.read(0xc90900,0x136c)
        self.results = []

    def call(self, name, *args):
        result = self.h.call(self.symbols[name] if name in self.symbols else name,args,
            max_instructions=100_000, record_stores=True,coverage=True,
            registers={name:0x12345678 for name in CALLEE_SAVED})
        self.results.append(result)
        self.assertTrue(result['returned'], result)
        self.assertIsNone(result['failure'], result)
        for name in CALLEE_SAVED: self.assertEqual(result['registers'][name],0x12345678)
        self.assertEqual(self.h.read(0xc90900,0x136c), self.initial_cursor)
        return result['return_value']

    def value(self,name): return int.from_bytes(self.h.read(self.symbols[name],4),'little')
    def text(self,value): return self.h.alloc(len(value)+1,data=value+b'\0')
    def open(self,text=b'CLEAR C1?'):
        return self.call('x70_dialog_confirm',self.text(text),self.symbols['dialog_probe_done'])

    def test_cancel_default_and_exactly_once(self):
        self.assertEqual(self.open(),1)
        self.assertEqual(self.call('x70_dialog_input',1,0),0)
        self.assertEqual(self.value('probe_results'),1)
        self.assertEqual(self.value('probe_ok'),0)
        self.call('x70_dialog_cancel')
        self.assertEqual(self.call('x70_dialog_input',1,0),0xffffffff)
        self.assertEqual(self.value('probe_results'),1)

    def test_review_starts_on_save_and_delivers_each_choice_once(self):
        for button in (0,1,2):
            with self.subTest(button=button):
                before=self.value('probe_results')
                self.assertEqual(self.call('dialog_probe_review',self.text(b'Save Changes To Original?')),1)
                self.assertEqual(int.from_bytes(self.h.read(self.symbols['x70_dialog_review_state']+8,4),'little'),0)
                if button==1: self.call('x70_dialog_input',5,0)
                for phase in (0x40,0x80): self.call('x70_dialog_input',1,phase)
                self.assertEqual(self.value('probe_results'),before)
                self.call('x70_dialog_input',9 if button==2 else 1,0)
                self.assertEqual(self.value('probe_results'),before+1)
                self.assertEqual(self.value('probe_ok'),button)
                self.call('x70_dialog_cancel')
                self.assertEqual(self.value('probe_results'),before+1)

    def test_review_scroll_is_independent_of_the_selected_button(self):
        title=b'Save Changes To '+b'N'*63+b'?'
        self.assertEqual(self.call('dialog_probe_review',self.text(title)),1)
        self.assertEqual(self.h.read(self.locals['review_title'],len(title)+1),title+b'\0')
        self.call('x70_dialog_input',5,0)
        for _ in range(3): self.call('x70_dialog_input',3,0)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['x70_dialog_review_state']+12,4),'little'),2)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['x70_dialog_review_state']+8,4),'little'),1)
        for _ in range(5): self.call('x70_dialog_input',2,0)
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['x70_dialog_review_state']+12,4),'little'),0)
        self.call('x70_dialog_input',4,0)
        self.assertEqual(self.call('x70_dialog_active'),1,'LEFT selects Save without canceling')
        self.assertEqual(int.from_bytes(self.h.read(self.symbols['x70_dialog_review_state']+8,4),'little'),0)
        self.call('x70_dialog_input',9,0)
        self.assertEqual(self.value('probe_ok'),2)
        self.assertEqual(self.value('x70_dialog_review_state'),0)

    def test_review_refuses_oversized_or_nonprintable_titles(self):
        for title in (b'',b'A'*96,b'Invalid\nTitle'):
            self.assertEqual(self.call('dialog_probe_review',self.text(title)),0)
            self.assertEqual(self.call('x70_dialog_active'),0)

    def test_ok_release_repeat_and_back(self):
        self.assertEqual(self.open(b'OVERWRITE KODACHROME 64?'),1)
        self.call('x70_dialog_input',2,0)
        for phase in (0x40,0x80): self.call('x70_dialog_input',1,phase)
        self.assertEqual(self.value('probe_results'),0)
        self.call('x70_dialog_input',1,0)
        self.assertEqual(self.value('probe_ok'),1)
        self.assertEqual(self.value('probe_results'),1)
        self.assertEqual(self.open(),1)
        self.call('x70_dialog_input',2,0)
        self.call('x70_dialog_input',9,0)
        self.assertEqual(self.value('probe_ok'),0)
        self.assertEqual(self.value('probe_results'),2)

    def test_closed_menu_rejects_stale_cursor(self):
        self.h.write(0xc91c68,bytes(4))
        self.initial_cursor=self.h.read(0xc90900,0x136c)
        self.assertEqual(self.open(),0)
        self.assertEqual(self.call('x70_dialog_message',self.text(b'SAVED')),0)
        self.assertEqual(self.value('probe_results'),0)

    def test_presented_review_is_bound_to_its_host_page(self):
        self.h.write(0xc90900, bytes(4))
        self.h.write(0xc91c68, bytes(4))
        self.initial_cursor = self.h.read(0xc90900, 0x136c)
        opener = [self.h.alloc(4)]
        self.h.stub(self.locals['x70_menu_page_presenting'], lambda ctx: 1,
                    label='declared native page presenter')
        self.h.stub(self.locals['x70_menu_page_opener'], lambda ctx: opener[0],
                    label='declared native presented page identity')
        self.assertEqual(self.call('dialog_probe_review', self.text(b'Save Changes To Original?')), 1)
        self.assertEqual(self.call('x70_dialog_input', 5, 0), 0)
        selected = self.h.read(self.symbols['x70_dialog_review_state'] + 8, 4)
        self.assertEqual(int.from_bytes(selected, 'little'), 1)
        self.assertEqual(self.call('x70_dialog_request_redraw'), 0)
        self.assertEqual(self.native_posts, [])
        opener[0] = self.h.alloc(4)
        self.assertEqual(self.call('x70_dialog_input', 1, 0), 0xffffffff)
        self.assertEqual(self.value('probe_results'), 1)
        self.assertEqual(self.value('probe_ok'), 2)

    def test_tree_review_follows_its_presenter_without_a_stock_cursor(self):
        self.h.write(0xc90900, bytes(4))
        self.h.write(0xc91c68, bytes(4))
        self.initial_cursor = self.h.read(0xc90900, 0x136c)
        title = self.text(b'Save Changes To Original?')
        self.call('dialog_probe_tree_presenter', 0)
        self.assertEqual(self.call('dialog_probe_review', title), 0)
        self.call('dialog_probe_tree_presenter', 1)
        self.assertEqual(self.call('dialog_probe_review', title), 1)
        self.assertEqual(self.value('probe_tree_redraws'), 1)
        self.assertEqual(self.call('x70_dialog_request_redraw'), 0)
        self.assertEqual(self.native_posts, [])
        self.call('x70_dialog_input', 5, 0)
        self.call('x70_dialog_input', 1, 0)
        self.assertEqual(self.value('probe_ok'), 1)
        self.assertEqual(self.value('probe_results'), 1)
        self.assertEqual(self.value('probe_tree_redraws'), 3)
        self.assertEqual(self.call('dialog_probe_review', title), 1)
        self.call('dialog_probe_tree_presenter', 0)
        self.call('FM_MenuDialog_cancelPresented')
        self.assertEqual(self.value('probe_ok'), 2)
        self.assertEqual(self.value('probe_results'), 2)
        self.assertEqual(self.value('probe_tree_redraws'), 4)

    def test_busy_invalid_and_capacity(self):
        for text in (b'',b'A'*28,b'A\nB',b'\x7f',b'\x80'):
            self.assertEqual(self.open(text),0)
        self.assertEqual(self.call('x70_dialog_confirm',0,self.symbols['dialog_probe_done']),0)
        self.assertEqual(self.call('x70_dialog_confirm',self.text(b'VALID'),0),0)
        self.assertEqual(self.open(b'A'*27),1)
        self.assertEqual(self.open(),0)
        self.assertEqual(self.call('x70_dialog_message',self.text(b'SAVED')),0)
        self.call('x70_dialog_cancel')
        self.assertEqual(self.value('probe_results'),1)

    def open2(self, title=b'EDIT/SAVE CUSTOM SETTING', line1=b'OVERWRITE RECIPE?', line2=b'ABCDEFGHIJKLMNOPQRSTUVWX'):
        return self.call('x70_dialog_confirm2',
                         0 if title is None else self.text(title),
                         0 if line1 is None else self.text(line1),
                         0 if line2 is None else self.text(line2), self.symbols['dialog_probe_done'])

    def rendered_lines(self):
        lines = []
        self.h.replace_payload(self.locals['drawing'],struct.pack('<I',1),reason='declared confirmation resource scope')
        def ascii_text(ctx):
            lines.append(ctx.read(ctx.arg(0),29).split(b'\0',1)[0])
            return 0
        self.h.stub(0x19c9620,ascii_text,label='declared ASCII boundary; real font rendering in RustBoard')
        for resource in (0x915,0x917,0x918): self.call('x70_dialog_resource',5,2,resource)
        return lines

    def test_title_two_lines_and_24_character_name(self):
        self.assertEqual(self.open2(),1)
        self.assertEqual(self.rendered_lines(),[b'EDIT/SAVE CUSTOM SETTING',b'OVERWRITE RECIPE?',b'ABCDEFGHIJKLMNOPQRSTUVWX'])
        self.call('x70_dialog_input',1,0)
        self.assertEqual(self.value('probe_results'),1)
        self.assertEqual(self.value('probe_ok'),0)

    def test_oversized_lines_cut_with_dot_and_are_copied(self):
        strings = [self.text(c*80) for c in (b'A',b'B',b'C')]
        self.assertEqual(self.call('x70_dialog_confirm2',*strings,self.symbols['dialog_probe_done']),1)
        for address in strings: self.h.write(address,b'CHANGED\0')
        self.assertEqual(self.rendered_lines(),[c*27+b'.' for c in (b'A',b'B',b'C')])

    def test_exact_line_capacity_and_one_character_over(self):
        self.assertEqual(self.open2(b'W'*28,b'W'*28,b'W'*29),1)
        self.assertEqual(self.rendered_lines(),[b'W'*28,b'W'*28,b'W'*27+b'.'])
        self.assertEqual(self.open2(),0)

    def test_new_optional_line_and_invalid_inputs(self):
        for title, line1, line2 in ((None,b'OK?',None),(b'',b'OK?',None),(b'TITLE',None,None),
                                   (b'TITLE',b'',None),(b'TITLE',b'OK?',b'X'*40+b'\n')):
            self.assertEqual(self.open2(title,line1,line2),0)
        self.assertEqual(self.open2(b'TITLE',b'OK?',None),1)
        self.assertEqual(self.rendered_lines(),[b'TITLE',b'OK?'])

    def test_legacy_title_and_blank_second_line(self):
        self.assertEqual(self.open(),1)
        self.assertEqual(self.rendered_lines(),[b'CONFIRM',b'CLEAR C1?'])

    def test_message_dismissal_and_left_cancel(self):
        for key in (1,4,9):
            self.assertEqual(self.call('x70_dialog_message',self.text(b'NO CARD')),1)
            self.call('x70_dialog_input',key,0x40)
            self.assertEqual(self.call('x70_dialog_active'),1)
            self.call('x70_dialog_input',key,0)
            self.assertEqual(self.call('x70_dialog_active'),0)
        self.assertEqual(self.value('probe_results'),0)
        self.assertEqual(self.open(),1)
        self.call('x70_dialog_input',4,0)
        self.assertEqual(self.value('probe_results'),1)
        self.assertEqual(self.value('probe_ok'),0)

    def test_callback_can_open_next_message(self):
        self.h.replace_payload(self.symbols['probe_chain'],struct.pack('<I',1),reason='declared callback chaining flag')
        self.assertEqual(self.open(),1)
        self.call('x70_dialog_input',1,0)
        self.assertEqual(self.value('probe_results'),1)
        self.assertEqual(self.call('x70_dialog_active'),1)
        self.call('x70_dialog_input',1,0x80)
        self.assertEqual(self.call('x70_dialog_active'),1)
        self.call('x70_dialog_input',1,0)
        self.assertEqual(self.call('x70_dialog_active'),0)
        self.assertEqual(self.value('probe_results'),1)

    def test_copied_text_and_scoped_state_restoration(self):
        text = self.text(b'CLEAR C1?')
        self.assertEqual(self.call('x70_dialog_confirm',text,self.symbols['dialog_probe_done']),1)
        self.h.write(text,b'CHANGED!!\0')
        self.assertEqual(self.h.read(self.locals['dialog_text'],10),b'CLEAR C1?\0')
        params = self.h.alloc(0x114a0, data=bytes(0x114a0))
        self.h.write(0xc61390,struct.pack('<I',params))
        self.h.write(params+0xd0d4,struct.pack('<I',0x123))
        self.h.write(0x18d0c98+0x1b8,struct.pack('<2I',4,4))
        self.h.write(0x18d0c98+0x68,b'\x88')
        palette = bytes(range(0x48))
        halfwords = bytes(range(0x10))
        self.h.write(0x184b670,palette)
        self.h.write(0x1849538,halfwords)
        def template(ctx):
            self.assertEqual(int.from_bytes(ctx.read(params+0xd0d4,4),'little'),0)
            self.assertEqual(ctx.read(0x18d0c98+0x1b8,8),bytes(8))
            self.assertEqual(ctx.read(0x18d0c98+0x68,1),b'\x88')
            self.assertEqual(int.from_bytes(ctx.read(self.locals['drawing'],4),'little'),1)
            return 0
        self.h.stub(0x19ed260,template,label='declared renderer boundary; pixels tested in RustBoard')
        self.assertEqual(self.call('x70_dialog_draw'),1)
        self.assertEqual(self.h.read(params+0xd0d4,4),struct.pack('<I',0x123))
        self.assertEqual(self.h.read(0x18d0c98+0x1b8,8),struct.pack('<2I',4,4))
        self.assertEqual(self.h.read(0x18d0c98+0x68,1),b'\x88')
        self.assertEqual(self.h.read(self.locals['drawing'],4),bytes(4))
        self.assertEqual(self.h.read(0x184b670,0x48),palette)
        self.assertEqual(self.h.read(0x1849538,0x10),halfwords)
        self.assertEqual(self.value('probe_results'),0)

    def test_lost_owner_cancels_once(self):
        self.assertEqual(self.open(),1)
        self.h.write(0xc90908,struct.pack('<I',1))
        self.initial_cursor=self.h.read(0xc90900,0x136c)
        self.assertEqual(self.call('x70_dialog_input',1,0),0xffffffff)
        self.call('x70_dialog_cancel')
        self.assertEqual(self.value('probe_results'),1)
        self.assertEqual(self.value('probe_ok'),0)

    def native_templates(self, warning=None):
        params = self.h.alloc(0x114a0, data=bytes(0x114a0))
        self.h.write(0xc61390,struct.pack('<I',params))
        calls=[]
        for address,label in ((0x19ed260,'confirm'),(0x19f7bec,'notice'),(0x19ed14c,'parent')):
            handler = warning if label == 'notice' and warning else lambda ctx,label=label:calls.append(label) or 0
            self.h.stub(address,handler,
                label='declared native scene template boundary; RustBoard proves pixels')
        return calls

    def test_native_scene_replaces_parent_and_skips_legacy_duplicate(self):
        calls=self.native_templates()
        self.call('x70_menu_cards_draw')
        self.assertEqual(calls,['parent'])
        self.assertEqual(self.open2(),1)
        self.call('x70_menu_cards_draw')
        self.assertEqual(calls,['parent','confirm'])
        self.assertEqual(self.call('x70_dialog_draw'),1)
        self.assertEqual(calls,['parent','confirm'])
        self.call('x70_dialog_input',2,0x40)
        self.call('x70_menu_cards_draw')
        self.assertEqual(calls,['parent','confirm','confirm'])
        self.call('x70_dialog_input',9,0)
        self.call('x70_menu_cards_draw')
        self.assertEqual(calls[-1],'parent')
        self.assertEqual(self.value('probe_results'),1)
        self.assertEqual(self.value('probe_ok'),0)

    def test_native_confirmation_scene_returns_to_exact_opener_after_cancel(self):
        self.assertEqual(self.call('x70_dialog_resolve_scene',0x1a2),0x1a2)
        self.assertEqual(self.open2(),1)
        self.assertEqual(self.call('x70_dialog_resolve_scene',0x188),0x1a2)
        self.assertEqual(self.call('x70_dialog_resolve_scene',0x1a2),0x1a2)
        self.call('x70_dialog_input',9,0)
        self.assertEqual(self.call('x70_dialog_resolve_scene',0x1a2),0x188)
        self.assertEqual(self.call('x70_dialog_resolve_scene',0x1a2),0x1a2)
        self.assertEqual(self.value('probe_results'),1)
        self.assertEqual(self.value('probe_ok'),0)
        self.assertEqual(self.call('x70_dialog_message',self.text(b'NO CARD')),1)
        self.assertEqual(self.call('x70_dialog_resolve_scene',0x188),0x188)

    def test_public_redraw_retains_native_confirmation_then_restores_parent(self):
        self.assertEqual(self.open(),1)
        self.assertEqual(self.native_posts,[(0x42e,0)])
        self.call('x70_menu_redraw')
        self.call('x70_dialog_input',2,0x40)
        self.assertEqual(self.native_posts,[(0x42e,0)]*3)
        self.call('x70_dialog_input',9,0)
        self.assertEqual(self.native_posts,[(0x42e,0)]*3)
        self.assertEqual(self.posts,[2])  # REDRAW passed to stock 41e9 helper
        self.assertEqual(self.value('probe_results'),1)
        self.assertEqual(self.value('probe_ok'),0)

    def test_native_redraw_declines_notice_lost_owner_and_close_barrier(self):
        self.assertEqual(self.call('x70_dialog_request_redraw'),0)
        self.assertEqual(self.call('x70_dialog_message',self.text(b'NO CARD')),1)
        self.assertEqual(self.call('x70_dialog_request_redraw'),0)
        self.assertEqual(self.native_posts,[])
        self.call('x70_dialog_cancel')
        self.assertEqual(self.open(),1)
        self.h.replace_payload(self.locals['x70_menu_close_pending'],struct.pack('<I',1),
            reason='declared menu-close barrier fixture')
        self.call('x70_menu_redraw')
        self.assertEqual(self.call('x70_dialog_request_redraw'),0)
        self.assertEqual(self.native_posts,[(0x42e,0)])
        self.h.replace_payload(self.locals['x70_menu_close_pending'],bytes(4),
            reason='declared menu-close barrier fixture cleared')
        self.h.write(0xc90908,struct.pack('<I',1))
        self.initial_cursor=self.h.read(0xc90900,0x136c)
        self.assertEqual(self.call('x70_dialog_request_redraw'),0)
        self.assertEqual(self.native_posts,[(0x42e,0)])

    def test_native_message_dismissal_and_owner_close_guards(self):
        calls=self.native_templates()
        self.assertEqual(self.call('x70_dialog_message',self.text(b'NO CARD')),1)
        self.call('x70_menu_cards_draw')
        self.assertEqual(calls,['notice'])
        self.call('x70_dialog_input',1,0x40)
        self.assertEqual(self.call('x70_dialog_active'),1)
        self.call('x70_dialog_input',1,0)
        self.call('x70_menu_cards_draw')
        self.assertEqual(calls,['notice','parent'])
        self.assertEqual(self.open(),1)
        self.h.replace_payload(self.locals['x70_menu_close_pending'],struct.pack('<I',1),
            reason='declared menu-close barrier fixture')
        self.assertEqual(self.call('x70_dialog_menu_scene'),0)
        self.h.replace_payload(self.locals['x70_menu_close_pending'],bytes(4),
            reason='declared menu-close barrier fixture cleared')
        self.h.write(0xc90908,struct.pack('<I',1))
        self.initial_cursor=self.h.read(0xc90900,0x136c)
        self.assertEqual(self.call('x70_dialog_menu_scene'),0)
        self.assertEqual(self.value('probe_results'),0)

    def test_native_warning_uses_opaque_context_and_stable_glyphs(self):
        cache = 0x18d0c98
        self.h.write(cache + 0x68, b'\x04')  # inherited card context
        observed = []
        def warning(ctx):
            observed.append((ctx.read(cache + 0x68, 1),
                             int.from_bytes(ctx.read(self.locals['native_rendering'], 4), 'little')))
            return 0
        self.native_templates(warning=warning)
        self.assertEqual(self.call('x70_dialog_message', self.text(b'FILE ERROR')), 1)
        self.call('x70_menu_cards_draw')
        self.assertEqual(observed, [(b'\x03', 1)])
        self.assertEqual(self.h.read(cache + 0x68, 1), b'\x04')
        self.assertEqual(int.from_bytes(self.h.read(self.locals['native_rendering'], 4), 'little'), 0)
        state = self.h.read(self.symbols['x70_dialog_message_state'], 16)
        active, owner, row, text = struct.unpack('<4I', state)
        self.assertEqual((active, owner, row), (1, self.cursor, 0))
        self.assertEqual(self.h.read(text, 11), b'FILE ERROR\0')
        self.call('x70_dialog_input', 2, 0)
        self.assertEqual(self.call('x70_dialog_active'), 1)
        self.call('x70_dialog_input', 1, 0)
        self.assertEqual(self.h.read(self.symbols['x70_dialog_message_state'], 4), bytes(4))

    def test_native_cached_foreground_is_repainted_above_the_reconstructed_paper(self):
        calls=self.native_templates()
        glyph=self.h.alloc(0xd4,data=bytes(0xd4))
        self.h.write(glyph+4,struct.pack('<I',0x1234))
        self.h.write(glyph+0x10,struct.pack('<II',3,1))
        self.h.write(0x184bcf8+15*8,struct.pack('<2I',glyph,glyph))
        paper=self.h.alloc(0xd4,data=bytes(0xd4))
        self.h.write(paper+0x14,struct.pack('<I',5))
        self.h.write(0x184bcf8+18*8,struct.pack('<2I',paper,paper))
        retired=[]
        self.h.stub(0x1b3bca4,lambda ctx:retired.append(ctx.arg(0)) or 0,
            label='declared stock foreground-handle retirement; RustBoard proves repaint')
        self.assertEqual(self.open(),1)
        self.call('x70_menu_cards_draw')
        self.assertEqual(calls,['confirm'])
        self.assertEqual(retired,[0x1234])
        self.assertEqual(self.h.read(glyph+4,4),bytes(4))
        self.assertEqual(self.h.read(glyph+0x10,4),bytes(4))
        # The bank walk has not yet installed a new handle in this unit test.
        self.call('x70_menu_cards_draw')
        self.assertEqual(retired,[0x1234])

    def test_unchanged_paper_keeps_cached_foreground_handles(self):
        self.native_templates()
        glyph=self.h.alloc(0xd4,data=bytes(0xd4))
        self.h.write(glyph+4,struct.pack('<I',0x1234))
        self.h.write(glyph+0x10,struct.pack('<II',3,1))
        self.h.write(0x184bcf8+15*8,struct.pack('<2I',glyph,glyph))
        paper=self.h.alloc(0xd4,data=bytes(0xd4))
        self.h.write(paper+0x10,struct.pack('<II',3,5))
        self.h.write(0x184bcf8+18*8,struct.pack('<2I',paper,paper))
        self.assertEqual(self.open(),1)
        self.call('x70_menu_cards_draw')
        self.assertEqual(self.h.read(glyph+4,4),struct.pack('<I',0x1234))
        self.assertEqual(self.h.read(glyph+0x10,4),struct.pack('<I',3))

    def test_native_scene_leaves_stock_cached_handles_owned_by_stock(self):
        calls=self.native_templates()
        object=self.h.alloc(0xd4,data=bytes(0xd4))
        self.h.write(object+4,struct.pack('<I',0x1234))
        self.h.write(object+0x14,struct.pack('<I',5))
        self.h.write(0x184bcf8+8,struct.pack('<2I',object,object))
        retired=[]
        for address in (0x1b3bc78,0x1b3bca4,0x19ca598):
            self.h.stub(address,lambda ctx,address=address:retired.append(address) or 0,
                label='declared cache-retirement observer; native early route must not call it')
        self.assertEqual(self.open(),1)
        self.call('x70_menu_cards_draw')
        self.assertEqual(calls,['confirm'])
        self.assertEqual(retired,[])
        self.assertEqual(self.h.read(object+4,4),struct.pack('<I',0x1234))

    def test_review_returns_all_queued_reset_packets_to_its_opener(self):
        self.native_templates()
        self.h.write(0x18d0c98+0x430,struct.pack('<H',0x17f)) # Declared native Q scene at entry.
        self.assertEqual(self.call('dialog_probe_review',self.text(b'Save Changes To Original?')),1)
        self.assertEqual(self.call('x70_dialog_resolve_scene',0x17f),0x1a2)
        self.call('x70_dialog_input',9,0)
        # Both alias gates and later queued button/scroll packets retain the
        # opener. Stock owns object retirement and reconstruction throughout.
        for event in (0x1a2,0x17f,0x1a2,0x17f,0x1a2):
            self.assertEqual(self.call('x70_dialog_resolve_scene',event),0x17f)
        self.assertEqual(self.call('x70_dialog_resolve_scene',0x188),0x188)
        self.assertEqual(self.call('x70_dialog_resolve_scene',0x1a2),0x1a2,
                         'A different native scene ends the completed review handoff')

    def test_inactive_guard_replays_stock_prologue(self):
        self.call(0x19caa30,3,4,0)
        # Stock zero-resource early return includes the original next word.
        pcs=self.results[-1]['executed']
        self.assertIn(0x19caa34,pcs)

    def test_native_button_fifth_argument_with_resource_guard(self):
        self.h.write(0x18d0c98+0x68,b'\x02')
        self.h.replace_payload(self.locals['drawing'],struct.pack('<I',1),reason='declared confirmation rendering scope')
        for address in (0x19f7a84,0x19f5f34,0x19c9388,0x19f7804,0x19ca7d8,
                        0x19f786c,0x19f78a8,0x19ca428,0x19f4fa4,0x19ca448,0x19f7838):
            self.h.stub(address,0,label='declared native button primitive boundary')
        images = []
        def fitted(ctx):
            images.append([ctx.arg(i) for i in range(5)])
            return 0
        self.h.stub(0x19cae8c,fitted,label='declared fitted-image argument observer')
        for selected, row in ((1,13),(0,11)):
            images.clear()
            self.call(0x19f6344,8,27,0x91b,0x91c,selected)
            self.assertEqual(images,[[8,row,20,2,0xff0002f1]])

    def live(self):
        self.h.write(0xc91c68,bytes(4))
        self.initial_cursor=self.h.read(0xc90900,0x136c)
        self.host=self.cursor

    def test_live_notice_copied_updated_and_owner_checked(self):
        self.live();text=self.text(b'SAVING...')
        self.assertEqual(self.call('x70_dialog_live_message',self.host,text),1)
        self.h.write(text,b'CHANGED!!\0')
        self.assertEqual(self.h.read(self.locals['dialog_text'],10),b'SAVING...\0')
        self.assertEqual(self.call('x70_dialog_live_message',self.host+4,self.text(b'FAILED')),0)
        self.call('x70_dialog_live_cancel',self.host+4)
        self.assertEqual(self.call('x70_dialog_active'),1)
        self.assertEqual(self.call('x70_dialog_live_message',self.host,self.text(b'SAVED')),1)
        self.assertEqual(self.h.read(self.locals['dialog_text'],6),b'SAVED\0')
        self.call('x70_dialog_live_cancel',self.host)
        self.assertEqual(self.call('x70_dialog_active'),0)
        self.assertEqual(len(self.posts),2)

    def test_live_notice_never_dismissed_by_key(self):
        self.live()
        self.assertEqual(self.call('x70_dialog_live_message',self.host,self.text(b'SAVING...')),1)
        for key in (1,2,3,4,5,9,0x27,0x31,0x211):
            for phase in (0,0x40,0x80):
                self.assertEqual(self.call('x70_dialog_input',key,phase),0)
        self.assertEqual(self.call('x70_dialog_active'),1)
        self.assertEqual(self.value('probe_results'),0)

    def test_live_notice_style_validation_and_replacement(self):
        self.live();text=self.text(b'SAVED')
        self.assertEqual(self.call('x70_dialog_live_message_style',self.host,text,2),0)
        self.assertEqual(self.posts,[])
        self.assertEqual(self.call('x70_dialog_live_message_style',self.host,text,0),1)
        self.assertEqual(int.from_bytes(self.h.read(self.locals['live_style'],4),'little'),0)
        self.assertEqual(self.call('x70_dialog_live_message_style',self.host+4,text,1),0)
        self.assertEqual(self.call('x70_dialog_live_message_style',self.host,text,1),1)
        self.assertEqual(int.from_bytes(self.h.read(self.locals['live_style'],4),'little'),1)

    def test_info_notice_uses_stock_no_icon_band_and_preserves_underlay(self):
        self.live()
        self.assertEqual(self.call('x70_dialog_live_message_style',self.host,self.text(b'SAVED'),0),1)
        palette=self.locals['ov48b_palette'];pane=self.locals['ov48b_halfwords']
        bank=self.locals['ov48u_panel_font'];lists=self.locals['ov48b_object_lists']
        previous=self.h.alloc(0xd4,data=bytes(0xd4))
        self.h.write(lists+8,struct.pack('<II',previous,previous))
        self.h.write(bank,struct.pack('<I',7))
        before=(self.h.read(palette,0x48),self.h.read(pane,16),self.h.read(bank,4))
        calls=[]
        def renderer(ctx):
            calls.append([ctx.arg(i) for i in range(9)])
            ctx.write(palette,bytes([0xa5])*0x48)
            ctx.write(pane,bytes([0x5a])*16)
            ctx.write(bank,struct.pack('<I',3))
            return 0
        self.h.stub(self.locals['overlay_draw_panel_with_text'],renderer,
            label='Declared neutral stock template, native fixture renders original bytes')
        self.assertEqual(self.call('x70_dialog_live_draw',self.host),1)
        self.assertEqual(calls,[[100,168,144,96,27,7,0,self.locals['dialog_text'],27]])
        self.assertEqual(self.h.read(lists+8,8),struct.pack('<II',previous,previous))
        self.assertEqual(before,(self.h.read(palette,0x48),self.h.read(pane,16),self.h.read(bank,4)))

    def test_live_notice_close_barrier_and_quiet_cancel(self):
        self.live()
        pending=self.symbols['x70_menu_close_pending']
        self.h.replace_payload(pending,struct.pack('<I',1),reason='Declared menu-close barrier')
        self.assertEqual(self.call('x70_dialog_live_message',self.host,self.text(b'SAVING...')),0)
        self.assertEqual(self.posts,[])
        self.h.replace_payload(pending,bytes(4),reason='Declared completed menu close')
        self.assertEqual(self.call('x70_dialog_live_message',self.host,self.text(b'SAVING...')),1)
        self.h.replace_payload(pending,struct.pack('<I',1),reason='Declared subsequent close barrier')
        self.assertEqual(self.call('x70_dialog_live_draw',self.host),0)
        self.call('x70_dialog_live_cancel',self.host)
        self.assertEqual(len(self.posts),1)
        self.assertEqual(self.call('x70_dialog_active'),0)

    def test_live_notice_draw_uses_stock_message_template_and_restores_state(self):
        self.live()
        self.assertEqual(self.call('x70_dialog_live_message',self.host,self.text(b'SAVING...')),1)
        palette=bytes(range(0x48));halfwords=bytes(range(0x10))
        self.h.write(0x184b670,palette);self.h.write(0x1849538,halfwords)
        params=self.h.alloc(0x114a0,data=bytes(0x114a0))
        self.h.write(0xc61390,struct.pack('<I',params))
        calls=[]
        self.h.stub(0x19f7bec,lambda ctx:calls.append([ctx.arg(i) for i in range(3)]) or 0,
                    label='Declared stock NO CARD template boundary; full host tests render on RustBoard')
        self.assertEqual(self.call('x70_dialog_live_draw',self.host+4),0)
        self.assertEqual(self.call('x70_dialog_live_draw',self.host),1)
        self.assertEqual(calls,[[0xbc6,0,0]])
        self.assertEqual(self.h.read(0x184b670,0x48),palette)
        self.assertEqual(self.h.read(0x1849538,0x10),halfwords)


if __name__ == '__main__': unittest.main()
