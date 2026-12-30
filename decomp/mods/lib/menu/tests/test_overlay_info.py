"""Film-picker canvas option. DriverHarness checks stock report/state isolation;
its renderer is an explicit boundary. overlay_info_render.py
executes the real renderer and verifies pixels/idle queues in RustBoard.
"""
import json
import struct
import unittest
from elftools.elf.elffile import ELFFile
if __package__:
    from . import test_overlay as overlay
else:
    from decomp.mods.lib.menu.tests import test_overlay as overlay
LIB, CURSOR, ACTIVE, modtest = overlay.LIB, overlay.CURSOR, overlay.ACTIVE, overlay.modtest

class OverlayInfoTests(unittest.TestCase):
    call, var, key = overlay.OverlayTests.call, overlay.OverlayTests.var, overlay.OverlayTests.key

    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB/'tests/overlay-info-probe')
        cls.manifest = json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        overlay.OverlayTests.setUp(self)
        self.requests, self.stock_scenes, self.render_calls = [], [], []
        self.h.stub(0x10e0140, lambda c: self.requests.append(c.arg(0)) or 0,
            label='declared stock full-scene request queue; native test executes queue')
        self.h.stub(0x19ee994, lambda c: self.stock_scenes.append(1) or 0,
            label='declared stock selected-setting canvas; native test renders stock')
        self.h.stub(0x19d5850, lambda c: self.render_calls.append((c.arg(0),c.arg(1),c.u32(self.symbols['overlay_rendering_clean']))) or 42,
            label='declared stock raster boundary; records actual wrapper scope, pixels tested in RustBoard')
        self.h.write(CURSOR, struct.pack('<I',0xa9cc2c))
        self.initial_cursor = self.h.read(CURSOR,0x136c)

    def report(self, clean=0):
        # Declared UILIB transaction fixture: isolate its local report adapter.
        self.h.replace_payload(self.symbols['overlay_rendering_clean'],struct.pack('<I',clean),
            reason='declared UILIB local report-adapter transaction data fixture')
        report=self.h.alloc(44,data=bytes(44))
        self.call('x70_menu_overlay_render_report',report)
        self.call('x70_menu_overlay_scene')
        self.h.replace_payload(self.symbols['overlay_rendering_clean'],bytes(4),
            reason='end declared UILIB local report-adapter transaction data fixture')
        return struct.unpack('<11i',self.h.read(report,44))

    def test_option_enters_picker_canvas_and_restores_full_live_scene(self):
        self.assertEqual(self.call('x70_menu_overlay_open_flags',self.symbols['probe_overlay'],1),0)
        self.assertEqual(self.requests,[])
        self.assertEqual(self.call('x70_menu_overlay_render',0x29,0x4000),42)
        self.assertEqual(self.render_calls[-1],(0xe3,0x4000,1))
        self.assertEqual(self.var('overlay_rendering_clean'),0)
        self.assertEqual(self.report(clean=1)[3],0x19a)
        self.assertEqual(self.stock_scenes,[])
        self.assertEqual(self.h.read(CURSOR,0x136c),self.initial_cursor)
        self.call('x70_menu_overlay_close')
        self.assertEqual(self.requests,[])
        self.assertEqual(self.var('x70_menu_overlay_flags'),0)
        self.assertEqual(self.call('x70_menu_overlay_render',0x29,0x4000),42)
        self.assertEqual(self.render_calls[-1],(0x29,0x4000,0))
        self.assertEqual(self.report()[3],5)
        self.assertEqual(len(self.stock_scenes),1)

    def test_foreground_retires_stock_outlines_before_drawing_and_hidden_preserves_them(self):
        self.assertEqual(self.call('probe_anchor',2),0)
        commands=self.symbols['ov48b_command_cache_view']
        self.h.write(commands,b'\x03')
        self.call('x70_menu_overlay_aux')
        self.assertEqual(self.h.read(commands,1),b'\x03')
        self.h.replace_payload(self.symbols['probe_foreground_visible'],struct.pack('<I',1),
            reason='foreground overlay visibility fixture')
        self.call('x70_menu_overlay_aux')
        self.assertEqual(self.var('probe_foreground_commands'),0)
        self.assertEqual(self.h.read(commands,1),b'\x01')
        self.h.replace_payload(self.symbols['probe_foreground_visible'],bytes(4),
            reason='foreground overlay dismissed fixture')
        self.h.write(commands,b'\x02')
        self.call('x70_menu_overlay_aux')
        self.assertEqual(self.h.read(commands,1),b'\x02')

    def test_foreground_flush_disables_an_already_collected_hardware_outline(self):
        self.call('probe_anchor',2)
        self.h.replace_payload(self.symbols['probe_foreground_visible'],struct.pack('<I',1),
            reason='foreground overlay visibility fixture')
        # One pending and already displayed auxiliary focus frame, bank 1.
        pending=self.symbols['ov48b_new_draw_cache']
        for address in (pending-0x2580,pending):
            self.h.write(address+60*32,struct.pack('<I',1))
        disabled=[]
        self.h.stub(0x1b3bdfc,  # ov48b_finish_display_update
            lambda c:disabled.append((c.arg(0),c.arg(1),c.arg(2))) or 0,
            label='observe native hardware rectangle disable submission')
        self.call('x70_menu_overlay_aux')
        from fujimod.emulator import registers
        cpu=self.h.board.cpus[0]
        cpu.reg_write(registers.CPACR,0xf00000)
        cpu.reg_write(registers.FPEXC,0x40000000)
        self.call(0x1b3b254)  # ov48b_flush_draw_cache
        self.assertEqual(disabled,[(1,0,0)])

    def test_exclusive_foreground_suppresses_passive_overlays_until_dismissal(self):
        draws=[]
        painter=self.symbols['probe_foreground_draw']
        self.h.stub(painter,lambda c:draws.append(1) or 0,
                    label='observe passive build-footer painter')
        self.assertEqual(self.call('probe_anchor',3),0)
        self.call('x70_menu_overlay_aux')
        self.assertEqual(len(draws),1)
        self.call('probe_anchor',2)
        self.h.replace_payload(self.symbols['probe_foreground_visible'],struct.pack('<I',1),
                               reason='exclusive report foreground visible')
        self.call('x70_menu_overlay_aux')
        self.assertEqual(len(draws),2)  # Foreground only, no passive visit.
        self.h.replace_payload(self.symbols['probe_foreground_visible'],bytes(4),
                               reason='exclusive report dismissed')
        self.call('x70_menu_overlay_aux')
        self.assertEqual(len(draws),3)

    def test_without_option_preserves_scene_report_and_redraw(self):
        self.call('x70_menu_overlay_open',self.symbols['probe_overlay'])
        self.assertEqual(self.requests,[])
        self.assertTrue(self.posts)
        self.call('x70_menu_overlay_render',0x29,0x4000)
        self.assertEqual(self.render_calls[-1],(0x29,0x4000,0))
        self.assertEqual(self.report()[3],5)
        self.assertEqual(len(self.stock_scenes),1)
        self.call('x70_menu_overlay_close')
        self.assertEqual(self.requests,[])

    def test_menu_keeps_its_real_scene_and_report(self):
        self.h.write(ACTIVE,struct.pack('<I',1))
        self.call('x70_menu_overlay_open_flags',self.symbols['probe_overlay'],1)
        self.assertEqual(self.requests,[])
        self.call('x70_menu_overlay_render',0xe3,0x4000)
        self.assertEqual(self.report()[3],5)
        self.assertEqual(len(self.stock_scenes),1)
        self.call('x70_menu_overlay_close')
        self.assertEqual(self.requests,[])

    def test_switching_option_off_restores_scene_without_closing(self):
        self.call('x70_menu_overlay_open_flags',self.symbols['probe_overlay'],1)
        self.call('x70_menu_overlay_open_flags',self.symbols['probe_overlay'],0)
        self.assertEqual(self.requests,[])
        self.assertEqual(self.call('x70_menu_overlay_active'),1)
        self.call('x70_menu_overlay_render',0x29,0x4000)
        self.assertEqual(self.report()[3],5)

    def test_invalid_flags_and_missing_draw_leave_state_unchanged(self):
        self.assertEqual(self.call('x70_menu_overlay_open_flags',0,1),0xffffffff)
        self.assertEqual(self.call('x70_menu_overlay_open_flags',self.symbols['probe_action'],1),0xffffffff)
        self.assertEqual(self.call('x70_menu_overlay_open_flags',self.symbols['probe_overlay'],2),0xffffffff)
        self.assertEqual(self.requests,[])
        self.assertEqual(self.var('x70_menu_overlay_flags'),0)
        self.assertEqual(self.call('x70_menu_overlay_active'),0)

    def test_scene_selection_precedes_the_alternate_renderer(self):
        self.h.stub(self.symbols['overlay_resolve_event_alias'],lambda c:c.arg(0),
            label='declared stock scene alias boundary; native test selects actual renderer')
        self.call('x70_menu_overlay_open_flags',self.symbols['probe_overlay'],1)
        self.assertEqual(self.call('x70_menu_overlay_resolve_scene',0x29),0xe3)
        self.assertEqual(self.call('x70_menu_overlay_resolve_scene',0x1a8),0x1a8)
        self.h.write(ACTIVE,struct.pack('<I',1))
        self.assertEqual(self.call('x70_menu_overlay_resolve_scene',0x29),0x29)
        self.h.write(ACTIVE,bytes(4))
        self.call('x70_menu_overlay_close')
        self.assertEqual(self.call('x70_menu_overlay_resolve_scene',0x29),0x29)

    def test_transient_event_content_remains_stock(self):
        self.call('x70_menu_overlay_open_flags',self.symbols['probe_overlay'],1)
        self.call('x70_menu_overlay_render',0x1a8,0x4000)
        self.assertEqual(self.render_calls[-1],(0x1a8,0x4000,0))

    def test_redraw_restores_only_our_picker_scene(self):
        self.h.stub(self.symbols['overlay_resolve_event_alias'],lambda c:c.arg(0),
            label='declared scene alias boundary; reset getter executes stock bytes')
        self.call('x70_menu_overlay_open_flags',self.symbols['probe_overlay'],1)
        self.assertEqual(self.call('x70_menu_overlay_resolve_scene',0x29),0xe3)
        self.h.write(0x18d0c98+0x430,struct.pack('<H',0xe3))
        self.assertEqual(self.call('x70_menu_overlay_redraw_scene'),0xe3)
        self.call('x70_menu_overlay_close')
        self.assertEqual(self.call('x70_menu_overlay_redraw_scene'),0x29)
        self.h.write(ACTIVE,struct.pack('<I',1))
        self.assertEqual(self.call('x70_menu_overlay_redraw_scene'),0xe3)
        self.h.write(ACTIVE,bytes(4))
        self.h.write(0x18d0c98+0x430,struct.pack('<H',0x1a8))
        self.assertEqual(self.call('x70_menu_overlay_redraw_scene'),0x1a8)
        self.call('x70_menu_overlay_resolve_scene',0x29)
        self.h.write(0x18d0c98+0x430,struct.pack('<H',0xe3))
        self.assertEqual(self.call('x70_menu_overlay_redraw_scene'),0xe3)

    def test_redraw_restores_when_option_is_disabled(self):
        self.h.stub(self.symbols['overlay_resolve_event_alias'],lambda c:c.arg(0),
            label='declared scene alias boundary; reset getter executes stock bytes')
        self.call('x70_menu_overlay_open_flags',self.symbols['probe_overlay'],1)
        self.call('x70_menu_overlay_resolve_scene',0x29)
        self.h.write(0x18d0c98+0x430,struct.pack('<H',0xe3))
        self.call('x70_menu_overlay_open_flags',self.symbols['probe_overlay'],0)
        self.assertEqual(self.call('x70_menu_overlay_redraw_scene'),0x29)
        self.assertEqual(self.call('x70_menu_overlay_active'),1)

if __name__=='__main__': unittest.main(verbosity=2)
