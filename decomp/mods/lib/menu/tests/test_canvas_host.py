"""Opt-in live host on DriverHarness; explicit packet/raster/queue boundaries.
The real-dispatcher C_REC=4 test is canvas_host_render.py on RustBoard.
"""
import json
import os
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile
if __package__:
    from . import test_overlay as base
else:
    from decomp.mods.lib.menu.tests import test_overlay as base

class HostTests(unittest.TestCase):
    var,key=base.OverlayTests.var,base.OverlayTests.key
    @classmethod
    def setUpClass(cls):
        cls.build=Path(os.environ['X70_CANVAS_HOST_BUILD']) if os.environ.get('X70_CANVAS_HOST_BUILD') else \
            base.modtest.runtime(base.LIB/'tests/canvas-host')
        cls.manifest=json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as f:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(f).get_section_by_name('.symtab').iter_symbols()}
    def call(self,name,*args):
        result=self.h.call(self.symbols.get(name,name),args,max_instructions=1_000_000)
        self.results.append(result);self.assertTrue(result['returned'],result.get('failure'))
        return result['return_value']
    def put(self,name,value):
        if isinstance(name,int):self.h.write(name,struct.pack('<I',value))
        else:self.h.replace_payload(self.symbols[name],struct.pack('<I',value),reason='Declared host fixture control')
    def array(self,name,n=4):return struct.unpack('<'+'I'*n,self.h.read(self.symbols[name],4*n))
    def setUp(self):
        self.results=[];base.OverlayTests.setUp(self)
        self.raster=[];self.objects=0
        arena=self.h.alloc(128*0xd4,data=bytes(128*0xd4))
        def fill(c):
            bank=c.u32(self.symbols['ov48u_panel_font']);entry=self.symbols['ov48b_object_lists']+8*bank
            prev=c.u32(entry+4);obj=arena+self.objects*0xd4;self.objects+=1
            if prev:c.write(prev,struct.pack('<I',obj))
            else:c.write(entry,struct.pack('<I',obj))
            c.write(entry+4,struct.pack('<I',obj))
            self.raster.append([c.arg(i) for i in range(7)])
            c.write(self.symbols['ov48b_palette']+0x3a,bytes(8))
            return 0
        self.h.stub(self.symbols['overlay_fill_pixel_rectangle'],fill,
            label='Declared stock rectangle constructor; actual rendering is canvas_host_render.py')
    def open(self,screen=10):
        self.call('ch_initial',screen);self.assertEqual(self.call('ch_open'),0)
        self.assertEqual(self.var('x70_menu_overlay_flags'),1)
    def test_held_left_and_right_adjust_more_than_once(self):
        self.open()
        for key in (4,5):
            before=self.var('ch_edit')
            for phase in (0,0x40,0x40):self.assertEqual(self.key(key,phase),(1,key))
            self.assertEqual(self.var('ch_edit')-before,3)
            self.assertEqual(self.key(key,0x80),(1,key))
        self.assertEqual(self.array('ch_navigation'),(0,0,0,0))
    def test_raw_owner_receives_native_press_before_navigation_and_owns_held_stream(self):
        self.assertEqual(self.call('ch_open_raw'),0)
        for key in (1,2,3,4,5,9,0x211,0x27):
            before=self.var('ch_raw_calls')
            for phase in (0,0x40,0x80):self.assertEqual(self.key(key,phase),(1,key))
            self.assertEqual(self.var('ch_raw_calls'),before+1)
            self.assertEqual(self.var('ch_raw_key'),key)
            self.assertEqual(self.var('ch_raw_phase'),0)
        self.assertEqual(self.var('ch_keys'),0)
        self.assertEqual(self.array('ch_navigation'),(0,0,0,0))
    def test_raw_owner_can_forward_internal_packets_and_cannot_consume_operation_notifications(self):
        self.assertEqual(self.call('ch_open_raw'),0);self.put('ch_raw_result',0xffffffff)
        for phase in (0,0x40,0x80):self.assertEqual(self.key(7,phase),(0,7))
        self.assertEqual(self.var('ch_raw_calls'),3)
        for key in (0x302,0x304,0x816):
            for phase in (0,0x40,0x80):self.notification(key,phase)
        self.assertEqual(self.var('ch_raw_calls'),3)
    def test_raw_close_retains_its_press_repeat_release_ownership(self):
        self.assertEqual(self.call('ch_open_raw'),0);self.put('ch_raw_result',2)
        for phase in (0,0x40,0x80):self.assertEqual(self.key(0x211,phase),(1,0x211))
        self.assertEqual(self.var('ch_raw_calls'),1)
        self.assertEqual(self.var('x70_menu_overlay_item'),0)
    def test_destination_row_direct_callback_and_legacy_goto(self):
        self.open(20)
        self.assertEqual(self.call('ch_goto_row',20,99),0)
        self.assertEqual(self.call('ch_query',1),2)
        self.call('ch_goto',20);self.assertEqual(self.call('ch_query',1),0)
        self.put('ch_action',1);self.put('ch_destination',60);self.put('ch_destination_row',1)
        self.key(1);self.key(1,0x80)
        self.assertEqual(self.call('ch_query',0),60);self.assertEqual(self.call('ch_query',1),1)
        self.assertEqual(self.array('ch_navigation'),(0,1,0,0))
        self.assertEqual(self.call('ch_goto_row',999,1),0xffffffff)
        self.assertEqual(self.call('ch_query',0),60)
    def test_saved_row_setter_clamps_notifies_once_and_honors_action(self):
        self.open(20)
        self.assertEqual(self.call('ch_set_row',99),0);self.assertEqual(self.call('ch_query',1),2)
        self.assertEqual(self.array('ch_event',6),(20,2,0,0,0,0xffffffff))
        self.call('ch_set_row',99);self.assertEqual(self.array('ch_navigation'),(1,0,0,0))
        self.put('ch_action',1);self.put('ch_destination',60);self.put('ch_destination_row',2)
        self.call('ch_set_row',1)
        self.assertEqual(self.call('ch_query',0),60);self.assertEqual(self.call('ch_query',1),2)
    def test_wrap_press_and_repeats_and_nonwrapping_edges(self):
        self.open(60)
        for key,expected in ((2,(2,1,0,2)),(3,(0,1,2,0))):
            observed=[]
            for phase in (0,0x40,0x40,0x40):
                self.key(key,phase);observed.append(self.call('ch_query',1))
            self.key(key,0x80);self.assertEqual(tuple(observed),expected)
        self.call('ch_goto',20);self.key(2);self.key(2,0x40);self.key(2,0x80)
        self.assertEqual(self.call('ch_query',1),0)
        self.call('ch_set_row',2);self.key(3);self.key(3,0x40);self.key(3,0x80)
        self.assertEqual(self.call('ch_query',1),2)
    def test_dynamic_counts_clamp_notify_only_movement_and_reset_on_mount(self):
        self.open(20);self.call('ch_goto_row',20,2)
        self.call('ch_set_rows',20,2);self.assertEqual(self.call('ch_query',1),1)
        self.assertEqual(self.array('ch_event',6),(20,1,2,0,0,0xffffffff))
        self.call('ch_set_rows',20,2);self.call('ch_set_rows',20,5)
        self.assertEqual(self.array('ch_navigation'),(1,0,0,0))
        self.call('ch_set_row',4);self.assertEqual(self.call('ch_query',1),4)
        self.call('ch_set_rows',60,1);self.assertEqual(self.call('ch_query',1),4)
        self.call('ch_goto_row',60,99);self.assertEqual(self.call('ch_query',1),0)
        self.assertEqual(self.call('ch_set_rows',999,5),0xffffffff)
        self.call('ch_close');self.open(20);self.call('ch_set_row',99)
        self.assertEqual(self.call('ch_query',1),2)
    def test_empty_single_and_close_barrier_row_updates(self):
        self.open(70);self.key(2);self.key(2,0x40);self.key(2,0x80)
        self.key(1);self.key(1,0x80);self.key(5);self.key(5,0x80)
        self.assertEqual(self.call('ch_query',1),0);self.assertEqual(self.array('ch_navigation'),(0,0,0,0))
        self.call('ch_set_rows',70,1);self.key(3);self.key(3,0x40);self.key(3,0x80)
        self.assertEqual(self.call('ch_query',1),0)
        self.call('ch_goto_row',20,2);before=len(self.posts)
        self.put('x70_menu_close_pending',1)
        self.assertEqual(self.call('ch_set_row',1),0xffffffff)
        self.assertEqual(self.call('ch_set_rows',20,1),0xffffffff)
        self.assertEqual(self.call('ch_set_rows',20,4),0)
        self.assertEqual(self.call('ch_query',1),2);self.assertEqual(len(self.posts),before)
        self.put('x70_menu_close_pending',0);self.call('ch_set_rows',20,0)
        self.assertEqual(self.call('ch_query',1),0)
    def test_empty_inline_rows_are_inert_and_clamp_callback_can_close(self):
        self.open(30);self.call('ch_set_rows',30,0)
        for phase in (0,0x40,0x80):self.key(5,phase)
        self.assertEqual(self.var('ch_inline_commits'),0)
        self.call('ch_goto_row',20,2);self.put('ch_action',2)
        self.assertEqual(self.call('ch_set_rows',20,1),0)
        self.assertEqual(self.var('x70_menu_overlay_item'),0)
        self.assertEqual(self.array('ch_event',6),(20,0,2,0,0,0xffffffff))
    def test_ok_and_back_once_with_stay_goto_close_actions(self):
        self.open()
        for phase in (0,0x40,0x80):self.assertEqual(self.key(1,phase),(1,1))
        self.assertEqual(self.array('ch_navigation'),(0,1,0,0))
        self.put('ch_action',1);self.put('ch_destination',20)
        self.assertEqual(self.key(1),(1,1));self.assertEqual(self.call('ch_query',0),20)
        self.key(1,0x80);self.put('ch_action',0)
        for phase in (0,0x40,0x80):self.key(3,phase)
        self.assertEqual(self.call('ch_query',1),2)
        self.assertEqual(self.call('ch_choice',7),0)
        self.assertEqual(self.array('ch_navigation'),(2,2,0,1))
        self.put('ch_action',2)
        for phase in (0,0x40,0x80):self.assertEqual(self.key(9,phase),(1,9))
        self.assertEqual(self.var('x70_menu_overlay_item'),0)
        self.assertEqual(self.array('ch_navigation'),(2,2,1,1))
    def test_busy_blocks_physical_codes_and_phases_and_retains_stream_on_clear(self):
        self.open();self.call('ch_busy',1)
        for key in (0,1,2,3,4,5,6,7,8,9,0xb,0x18,0x19,0x27,0x31,0x211,0x23a,0x2ff):
            for phase in (0,0x40,0x80):self.assertEqual(self.key(key,phase),(1,key))
        self.assertEqual(self.var('ch_keys'),0);self.assertEqual(self.array('ch_navigation'),(0,0,0,0))
        self.key(0x211);self.call('ch_busy',0)
        for phase in (0x40,0x80):self.assertEqual(self.key(0x211,phase),(1,0x211))
        for phase in (0,0x40,0x80):self.assertEqual(self.key(0x211,phase),(0,0x211))
        self.assertEqual(self.var('ch_unused_input'),0)
    def test_busy_passes_stock_operation_notifications_unchanged(self):
        self.open();self.call('ch_busy',1)
        for key in (0x302,0x304,0x31a,0x816,0x82f,0x830,0x83a,0x931,0xa05,0xffffffff):
            for phase in (0,0x40,0x80):self.assertEqual(self.key(key,phase),(0,key))
        self.assertEqual(self.var('ch_keys'),0)
        self.assertEqual(self.array('ch_navigation'),(0,0,0,0))
    def notification(self,key,phase=0):
        raw=struct.pack('<2I2HI',key,0x2090000,phase,0x1234,0x89abcdef)
        packet=self.h.alloc(16,data=raw)
        self.assertEqual(self.call('x70_menu_read_event',packet),0)
        self.assertEqual(self.h.read(packet,16),raw)
    def test_notifications_during_busy_save_preserve_notice_and_owned_key_streams(self):
        self.open();self.key(4);self.call('ch_busy',1);self.call('ch_notice_style',0)
        streams=self.h.read(self.symbols['streams'],32*12)
        before=len(self.posts)
        for key in (0x300,0x302,0x816,0x83a,0x931,0xa05):
            for phase in (0,0x40,0x80):self.notification(key,phase)
        self.assertEqual(self.h.read(self.symbols['streams'],32*12),streams)
        self.assertEqual(self.call('ch_query',4),1);self.assertEqual(len(self.posts),before)
        self.assertEqual(self.var('ch_keys'),1)
        self.call('ch_busy',0)
        for phase in (0x40,0x80):self.assertEqual(self.key(4,phase),(1,4))
        self.assertEqual(self.var('ch_keys'),1)
        self.key(4);self.assertEqual(self.var('ch_keys'),2)
    def test_notifications_pass_close_barrier_without_losing_rewritten_entry(self):
        row=next(i for i in range(64) if self.call('x70_menu_row_item',0xa9cc2c,i)==self.symbols['ch_action_item'])
        self.put(base.CURSOR,0xa9cc2c);self.put(base.CURSOR+8,row);self.put(base.ACTIVE,1)
        self.assertEqual(self.key(5),(0,9));self.call('ch_busy',1)
        self.put(base.ACTIVE,0);self.put('x70_menu_close_pending',1)
        before=len(self.posts)
        for key in (0x302,0x83a):
            for phase in (0,0x40,0x80):self.notification(key,phase)
        self.assertEqual(self.var('x70_menu_close_pending'),1)
        self.assertEqual(self.var('x70_menu_rewrite_keys'),1<<5)
        self.assertEqual(len(self.posts),before)
        for phase in (0x40,0x40,0x80):self.assertEqual(self.key(5,phase),(0,9))
        self.assertEqual(self.var('x70_menu_rewrite_keys'),0)
        self.assertEqual(self.var('ch_keys'),0)
        self.assertEqual(self.array('ch_navigation'),(0,0,0,0))
        self.put('x70_menu_close_pending',0)
        self.assertEqual(self.key(5),(1,5));self.key(5,0x80)
        self.assertEqual(self.var('ch_keys'),0)
        self.call('ch_busy',0);self.key(5);self.assertEqual(self.var('ch_keys'),1)
    def test_notifications_never_drain_overflow_or_closed_host_streams(self):
        self.open();self.call('ch_busy',1)
        for key in range(0x100,0x128):self.key(key)
        self.assertEqual(self.var('excess_streams'),8)
        streams=self.h.read(self.symbols['streams'],32*12)
        for close in (False,True):
            if close:self.call('ch_busy',0);self.call('ch_close')
            before=len(self.posts)
            for key in (0x300,0x83a,0xa05,0xffffffff):
                for phase in (0,0x40,0x80):self.notification(key,phase)
            self.assertEqual(self.var('excess_streams'),8)
            self.assertEqual(self.h.read(self.symbols['streams'],32*12),streams)
            self.assertEqual(len(self.posts),before)
        for key in range(0x100,0x128):
            self.assertEqual(self.key(key,0x40),(1,key));self.assertEqual(self.key(key,0x80),(1,key))
        self.assertEqual(self.var('excess_streams'),0)
        self.assertEqual(self.key(0x128),(0,0x128))
    def test_entry_key_repeats_release_go_to_stock_rewritten_before_host(self):
        row=next(i for i in range(64) if self.call('x70_menu_row_item',0xa9cc2c,i)==self.symbols['ch_action_item'])
        self.put(base.CURSOR,0xa9cc2c);self.put(base.CURSOR+8,row);self.put(base.ACTIVE,1)
        before=len(self.posts)
        self.assertEqual(self.key(5),(0,9));self.assertEqual(len(self.posts),before)
        self.put(base.ACTIVE,0)
        for phase in (0x40,0x40,0x80):self.assertEqual(self.key(5,phase),(0,9))
        self.assertEqual(self.var('ch_keys'),0);self.assertEqual(self.array('ch_navigation'),(0,0,0,0))
        self.assertEqual(self.key(5),(1,5));self.assertEqual(self.var('ch_keys'),1)
    def test_unused_shutter_ael_q_playback_pass_unchanged_bypassing_legacy_input(self):
        self.open()
        for key in (0x18,0x19,0x27,0x31,0xb,0x211):
            for phase in (0,0x40,0x80):self.assertEqual(self.key(key,phase),(0,key))
        self.assertEqual(self.var('ch_unused_input'),0)
    def test_screen_transition_close_reopen_preserve_old_direction_ownership(self):
        self.open();self.key(4);self.call('ch_goto',20)
        self.assertEqual(self.key(4,0x40),(1,4));self.assertEqual(self.array('ch_navigation'),(0,0,0,0))
        self.call('ch_close');self.open()
        self.assertEqual(self.key(4,0x40),(1,4));self.assertEqual(self.var('ch_keys'),1)
        self.key(4,0x80);self.key(4);self.assertEqual(self.var('ch_keys'),2)
    def test_busy_invalidates_held_directions_until_release(self):
        self.open();self.key(4);self.call('ch_busy',1);self.call('ch_busy',0)
        self.key(4,0x40);self.key(4,0x80);self.assertEqual(self.var('ch_keys'),1)
        self.key(4);self.assertEqual(self.var('ch_keys'),2)
    def test_close_barrier_forbids_notice_and_redraw_and_body_callbacks(self):
        self.open();before=len(self.posts);self.put('x70_menu_close_pending',1)
        self.call('ch_busy',1);self.assertEqual(self.call('ch_notice',0),0xffffffff)
        self.call('x70_menu_overlay_aux');self.assertEqual(self.var('ch_bodies'),0)
        self.call('ch_busy',0);self.assertEqual(self.call('ch_close'),0)
        self.assertEqual(len(self.posts),before);self.assertEqual(self.var('x70_menu_overlay_item'),0)
    def test_busy_owns_new_scanner_streams_during_entry_close_barrier(self):
        for active in (1,0):
            with self.subTest(menu_active=active):
                self.open();self.call('ch_busy',1)
                self.put(base.ACTIVE,active);self.put('x70_menu_close_pending',1)
                before=len(self.posts)
                for key in (1,2,4,5,0x18,0x31,0x211,0x23a):
                    self.assertEqual(self.key(key),(1,key))
                    self.assertEqual(self.key(key,0x40),(1,key))
                self.notification(0x83a)
                self.assertEqual(self.var('ch_keys'),0)
                self.assertEqual(self.array('ch_navigation'),(0,0,0,0))
                self.assertEqual(len(self.posts),before)
                self.call('ch_busy',0)
                self.assertEqual(len(self.posts),before)
                self.put(base.ACTIVE,0);self.put('x70_menu_close_pending',0)
                for key in (1,2,4,5,0x18,0x31,0x211,0x23a):
                    self.assertEqual(self.key(key,0x40),(1,key))
                    self.assertEqual(self.key(key,0x80),(1,key))
                self.assertEqual(self.var('ch_keys'),0)
                self.assertEqual(self.array('ch_navigation'),(0,0,0,0))
                self.assertEqual(self.key(0x211),(0,0x211))
                self.key(5);self.key(5,0x80)
                self.assertEqual(self.var('ch_keys'),1)
                self.call('ch_close')
                self.put('ch_keys',0)
    def test_inline_home_commits_each_step_ok_back_plain_navigation(self):
        self.open(30)
        for phase in (0,0x40,0x40,0x80):self.key(5,phase)
        self.assertEqual(self.var('ch_inline_commits'),3);self.assertEqual(self.array('ch_popup_calls'),(0,0,0,0))
        self.key(1);self.key(1,0x80);self.key(9);self.key(9,0x80)
        self.assertEqual(self.array('ch_navigation'),(0,1,1,3))
        self.assertEqual(self.var('ch_inline_commits'),3)
    def test_popup_back_discards_original_after_preview_mutates_current(self):
        self.put('ch_popup_current',1);self.open(50)
        for phase in (0,0x40,0x80):self.key(3,phase)
        self.assertEqual(self.var('ch_popup_current'),3)
        for phase in (0,0x40,0x80):self.key(9,phase)
        self.assertEqual(self.var('ch_discard_previous'),1);self.assertEqual(self.var('ch_popup_current'),1)
        self.assertEqual(self.array('ch_popup_calls'),(1,2,0,1))
        self.assertEqual(self.var('ch_popup_commits'),0)
        self.key(3);self.assertEqual(self.array('ch_popup_calls'),(1,2,0,1))
    def test_popup_accept_commits_once_and_never_reenters_on_repeat(self):
        self.open(50);self.key(3);self.key(3,0x80)
        for phase in (0,0x40,0x80):self.key(1,phase)
        self.key(1);self.key(1,0x80)
        self.assertEqual(self.var('ch_popup_commits'),1);self.assertEqual(self.array('ch_popup_calls'),(1,1,1,0))
        self.assertEqual(self.array('ch_navigation'),(1,0,0,1))
    def test_popup_entry_waits_until_close_barrier_is_finished(self):
        self.put(base.ACTIVE,1);self.open(50)
        self.assertEqual(self.array('ch_popup_calls'),(0,0,0,0));self.assertEqual(self.call('ch_ready'),0)
        self.put(base.ACTIVE,0);self.put('x70_menu_close_pending',1)
        self.assertEqual(self.call('ch_ready'),0)
        self.put('x70_menu_close_pending',0);self.assertEqual(self.call('ch_ready'),1)
        self.assertEqual(self.array('ch_popup_calls'),(1,0,0,0))
        self.put('x70_menu_close_pending',1)
        self.assertEqual(self.call('ch_close'),0xffffffff)
        self.assertEqual(self.array('ch_popup_calls'),(1,0,0,0))
        self.put('x70_menu_close_pending',0);self.assertEqual(self.call('ch_close'),0)
        self.assertEqual(self.array('ch_popup_calls'),(1,0,0,1))
    def test_busy_notice_stock_template_owned_and_explicitly_cleared(self):
        self.open();self.call('ch_busy',1);self.assertEqual(self.call('ch_notice',0),0)
        params=self.h.alloc(0x114a0,data=bytes(0x114a0));self.put(0xc61390,params)
        templates=[]
        self.h.stub(self.symbols['overlay_draw_modal_choice_panel'],lambda c:templates.append([c.arg(i) for i in range(3)]) or 0,
            label='Declared stock NO CARD template boundary; native pixels are separate')
        self.call('x70_menu_overlay_aux');self.assertEqual(templates,[[0xbc6,0,0]])
        self.assertEqual(self.var('ch_draws'),0)
        self.key(1);self.key(1,0x80);self.assertEqual(self.call('ch_query',4),1)
        self.assertEqual(self.call('ch_notice',1),0);self.assertEqual(self.call('ch_notice',2),0)
        self.call('ch_busy',0);self.assertEqual(self.call('ch_query',4),0)
    def test_optional_notice_style_and_default_warning(self):
        self.open()
        seen=[]
        self.h.stub(self.symbols['overlay_draw_panel_with_text'],
            lambda c:seen.append(('INFO',c.arg(2),c.arg(3))) or 0,
            label='Declared stock backup-completion panel; native pixels tested separately')
        self.h.stub(self.symbols['overlay_draw_modal_choice_panel'],
            lambda c:seen.append(('WARNING',c.arg(0))) or 0,
            label='Declared original stock warning renderer')
        self.assertEqual(self.call('ch_notice_style',0),0);self.call('x70_menu_overlay_aux')
        self.assertEqual(seen,[('INFO',144,96)])
        self.assertEqual(self.call('ch_notice_style',2),0xffffffff)
        self.assertEqual(self.call('ch_notice',1),0);self.call('x70_menu_overlay_aux')
        self.assertEqual(seen[-1],('WARNING',0xbc6))
        self.put('x70_menu_close_pending',1)
        self.assertEqual(self.call('ch_notice_style',0),0xffffffff)
    def test_body_remains_consumer_parameter_and_no_draw_on_close(self):
        self.open();self.call('x70_menu_overlay_aux')
        self.assertEqual(self.raster[0][:4],[240,240,399,359])
        self.h.replace_payload(self.symbols['ch_body'],struct.pack('<4i',0,230,640,210),reason='Consumer per-pass geometry')
        self.call('x70_menu_overlay_aux');self.assertEqual(self.raster[-2][:4],[240,242,399,361])
        draws=self.var('ch_draws');self.call('ch_close');self.call('x70_menu_overlay_aux')
        self.assertEqual(self.var('ch_draws'),draws)
    def test_busy_overflow_keeps_ownership_until_all_streams_drain(self):
        self.open();self.call('ch_busy',1)
        for key in range(0x100,0x128):self.assertEqual(self.key(key),(1,key))
        self.assertEqual(self.call('ch_query',2)&1,1)
        self.call('ch_busy',0);self.call('ch_close')
        for key in range(0x100,0x128):
            self.assertEqual(self.key(key,0x40),(1,key));self.assertEqual(self.key(key,0x80),(1,key))
        self.assertEqual(self.key(0x128),(0,0x128))

if __name__=='__main__':unittest.main(verbosity=2)
