"""Picker data/readers and notification ownership; pixels/USB gate use RustBoard."""
from pathlib import Path
from hashlib import sha256
import json
import os
import struct
import unittest
from elftools.elf.elffile import ELFFile
ROOT=Path(__file__).resolve().parents[5]
LIB=Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests import shared_words
from tools.emulator.prepare.core_devices import system_timers
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source

class PickerTests(unittest.TestCase):
    BUILD_ENV='X70_PICKER_BUILD'
    BUILD_SOURCES=('picker-probe',)
    @classmethod
    def setUpClass(cls):
        selected=os.environ.get(cls.BUILD_ENV)
        cls.build=(Path(selected) if selected else modtest.runtime(LIB/'tests'/cls.BUILD_SOURCES[-1]))
        cls.manifest=json.loads((cls.build/'manifest.json').read_text())
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
    def setUp(self):
        payloads=[]
        for r in self.manifest['regions']:
            b=(self.build/r['file']).read_bytes();self.assertEqual(sha256(b).hexdigest(),r['sha256'])
            payloads.append((int(r['address'],16),b))
        self.h=FirmwareHarness(firmware=firmware_for_source(__file__), sections=('resources2','resources3','kernel0','section4','section5','overlay48'),
            ram_fixture=((0xc90900,bytes(0x136c)),(0x15e4f48,struct.pack('<H',4))),payloads=payloads,
            patches=shared_words.patches(self.manifest['words'], ('resources2','resources3','kernel0','section4','section5','overlay48')))
        self.h.attach(system_timers())
        self.redraws=[]
        self.h.stub(0x10dfea4,lambda ctx:self.redraws.append('redraw') or 0,
                    label='declared asynchronous redraw boundary; native tests execute the queue')
        self.h.stub(0x103c528,0,label='declared normalized UI packet boundary')
        self.h.write(0xcbd3e0,struct.pack('<I',3))
        self.call('menu_input_boot')
        self.call('x70_menu_shooting_init')
    def call(self,name,*args):
        r=self.h.call(self.symbols[name],args,max_instructions=300_000)
        self.assertTrue(r['returned'],r.get('failure'));return r['return_value']
    def word(self,name,index=0):return int.from_bytes(self.h.read(self.symbols[name]+4*index,4),'little')
    def key(self,key,phase=0):return self.call('x70_picker_key',self.symbols['picker_overlay'],key,phase)
    def scope(self,on):
        self.h.replace_payload(self.symbols['drawing'],struct.pack('<I',on),reason='declared UILIB picker-reader transaction, no raster stub')
    def test_shared_mode_read_keeps_picker_scope_and_stock_index(self):
        before=self.h.read(0xc90900,0x136c)
        raw=self.call('ui_menu_get_report_field_04')
        self.assertEqual(self.call('get_current_overlay_mode'),raw)
        self.call('picker_probe',0)
        self.scope(1)
        self.assertEqual(self.call('get_current_overlay_mode'),1)
        self.assertEqual(self.call('ui_menu_get_report_field_04'),raw)
        self.scope(0)
        self.assertEqual(self.call('get_current_overlay_mode'),raw)
        self.assertEqual(self.h.read(0xc90900,0x136c),before)
    def test_three_records_reach_original_stock_readers_without_cursor_writes(self):
        before=self.h.read(0xc90900,0x136c)
        self.assertEqual(self.call('picker_probe',0),0);self.scope(1)
        self.assertEqual(self.call('apply_menu_action_six'),self.symbols['three_storage_rows'])
        self.assertEqual(self.call('apply_menu_action_seven'),self.symbols['three_storage_rows']+66)
        self.assertEqual(self.call('ov48_menu_step_action_five',0),0xff00042a)
        self.assertEqual(self.call('ov48_menu_step_action_five',2),0xff000422)
        self.assertEqual(self.call('menu_offset_is_in_range',3),0)
        self.scope(0);self.assertEqual(self.h.read(0xc90900,0x136c),before)
    def test_twenty_four_rows_are_visible_and_last_bitmap_is_readable(self):
        self.assertEqual(self.call('picker_probe',1),0);self.scope(1)
        self.assertEqual(self.call('menu_offset_is_in_range',23),1)
        self.assertEqual(self.call('ov48_menu_step_action_five',23),0xff00042a)
        self.assertEqual(self.call('ov48_menu_step_selectable_entry',23),0)
        self.scope(0)
    def test_repeats_notify_highlight_and_wrap_without_apply(self):
        self.call('picker_probe',0)
        self.key(3);self.key(3,0x40);self.key(3,0x40)
        self.assertEqual(self.call('x70_picker_index'),0)
        self.assertEqual(self.word('picker_events'),4)
        self.key(2);self.assertEqual(self.call('x70_picker_index'),2)
    def test_held_navigation_keeps_callbacks_with_one_pending_redraw(self):
        self.call('picker_probe',0)
        before=len(self.redraws)
        self.key(3);self.key(3,0x40);self.key(3,0x40)
        self.assertEqual(self.word('picker_events'),4)
        self.assertEqual(self.call('x70_picker_index'),0)
        self.assertEqual(len(self.redraws),before+1)
        self.h.stub(0x1b04024,0,label='declared panel boundary; this case checks request admission, not pixels')
        self.call('x70_picker_scene')
        self.key(2)
        self.assertEqual(self.word('picker_events'),5)
        self.assertEqual(self.call('x70_picker_index'),2)
        self.assertEqual(len(self.redraws),before+2)
    def test_ok_notifies_once_back_closes_and_old_repeat_is_retired(self):
        self.call('picker_probe',0);self.key(1);self.key(1,0x40);self.key(1,0x80)
        self.assertEqual(self.word('picker_events',1),1)
        self.key(3);self.key(9);self.assertEqual(self.call('x70_picker_active'),0)
        self.assertEqual(self.word('picker_events',2),1)
        self.h.stub(0x19d52f0,0,label='declared REC renderer completion; native tests execute the renderer')
        self.call('x70_picker_rec_render',0x29,0)
        self.call('picker_probe',1);self.key(3,0x40)
        self.assertEqual(self.call('x70_picker_index'),0)
    def test_close_retires_tick_replays_until_rec_render_completes(self):
        self.call('picker_probe',1)
        self.call('x70_menu_overlay_tick_redraw',2)
        before=len(self.redraws)
        self.key(9)
        self.assertEqual(len(self.redraws),before+1) # one required REC request
        self.call('x70_menu_overlay_tick_redraw',2)
        self.call('x70_menu_overlay_tick_redraw',2)
        self.assertEqual(len(self.redraws),before+1)
        self.assertEqual(self.call('picker_probe',0),0xffffffff)
        self.h.stub(0x19d52f0,0,label='declared REC renderer completion; native tests execute the renderer')
        self.call('x70_picker_rec_render',0x29,0)
        self.call('x70_menu_overlay_tick_redraw',2)
        self.assertEqual(len(self.redraws),before+2)
        self.assertEqual(self.call('picker_probe',0),0)
    def test_invalid_and_busy_open_preserve_active_list(self):
        self.assertEqual(self.call('x70_picker_open',0,0),0xffffffff)
        self.assertEqual(self.call('x70_picker_open',self.symbols['three'],3),0xffffffff)
        self.call('picker_probe',0)
        self.assertEqual(self.call('picker_probe',1),0xffffffff)
        self.assertEqual(self.call('x70_picker_active'),self.symbols['three'])
    def test_first_notification_waits_for_real_menu_close_barrier(self):
        self.h.write(0xc91c68,struct.pack('<I',1))
        self.call('picker_probe',0)
        self.assertEqual(self.word('x70_picker_node',6),0)
        self.assertEqual(self.word('x70_picker_node',7),0)
        self.assertEqual(self.word('picker_events'),0)
        self.assertEqual(self.call('x70_picker_ready'),0)
        self.h.write(0xc91c68,bytes(4))
        self.h.write(0x15e4f48,struct.pack('<H',23))
        self.assertEqual(self.call('x70_picker_ready'),0)
        self.assertEqual(self.word('picker_events'),0)
        self.assertEqual(self.call('x70_picker_scene'),0)
        self.assertEqual(self.h.read(0x15e4f48,2),struct.pack('<H',23))
        self.h.write(0x15e4f48,struct.pack('<H',4))
        self.assertEqual(self.call('x70_picker_ready'),1)
        self.assertEqual(self.word('picker_events'),1)
        self.assertEqual(self.word('x70_picker_node',6),self.symbols['three_storage_children'])
        self.call('x70_picker_close',self.symbols['three'])
        self.assertEqual(self.word('x70_picker_node',6),0)
        self.assertEqual(self.word('x70_picker_node',7),0)
        self.call('x70_picker_ready');self.assertEqual(self.word('picker_events'),1)
    def test_unused_key_passes_unchanged(self):
        self.call('picker_probe',0)
        self.assertEqual(self.key(0x31),0xffffffff)

if __name__=='__main__':unittest.main()
