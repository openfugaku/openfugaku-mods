"""The composite DRIVE action retains native keys and round-trips ND names."""
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile
ROOT=Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.walkthroughs.inventory import Inventory

class DriveActionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=modtest.runtime('software-nd')
        with (cls.build/'mods.elf').open('rb') as stream:
            elf=ELFFile(stream)
            cls.s={s.name:s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
            cls.layout=struct.unpack('<19I',elf.get_section_by_name('.x70mod.qfn_walkthrough_layout').data())
        cls.s={**Inventory(cls.build).camera_catalog.stock_symbols(),**cls.s}
    def setUp(self):
        self.f=NativeFixture(self.build,max_instructions=100_000_000)
        # ScreenOn reserves the ND setting and registers its DRIVE mode.
        # Background builds the SHOOTING values and enrolls the stock DRIVE binding.
        for init in self.f.manifest['inits']:
            if init['stage']=='overlays' and init['name'] in ('x70_menu_shooting_init','qfn_stock_init'):
                self.f.call(int(init['address'],16))
        self.assertEqual(self.f.get(self.s['software_nd_drive_status']),0)
        self.action=self.call('qfn_stock_action_for_setting',0x268)
        self.assertNotEqual(self.action,0)
        self.native=struct.unpack('<10I',self.f.h.read(self.s['x70_stock_action_native_ops'],40))

    def test_menu_item_is_registered_in_shooting_menu(self):
        shooting=self.s['ui_shooting_menu_node']
        item_node=self.call('x70_menu_item_node',self.s['software_nd_item'])
        self.assertNotEqual(item_node,0)
        self.assertEqual(self.f.get(item_node+0x14),shooting)
        children=self.f.get(shooting+0x18)
        rows=[]
        for index in range(64):
            key,node=struct.unpack('<iI',self.f.h.read(children+8*index,8))
            if key==0x7ffffffe:break
            if node==item_node:rows.append(key)
        self.assertEqual(rows,[0x1a5])

    def call(self,name,*args):return self.f.call(self.s[name],args)
    def text(self,value):return self.f.h.read(value,128).split(b'\0',1)[0].decode()
    def test_native_prefix_and_all_named_nd_values(self):
        count=self.f.call(self.native[0],(self.action,))
        self.assertEqual(self.call('action_count',self.action),count+5)
        for index in range(count):
            self.assertEqual(self.call('action_key',self.action,index),self.f.call(self.native[1],(self.action,index)))
        for index,name in enumerate(('auto','nd2','nd4','nd8','nd16')):
            key=(32<<16)+index+1
            self.assertEqual(self.call('action_key',self.action,count+index),key)
            expected='software_nd_'+name
            self.assertEqual(self.text(self.call('action_name',self.action,key)),expected)
            value=self.f.h.alloc(32,data=expected.encode()+b'\0')
            self.assertEqual(self.call('action_named',self.action,value),key)
            self.assertEqual(self.call('action_allowed',self.action,key),1)
            ops=struct.unpack('<10I',self.f.h.read(self.f.get(self.action),40))
            self.assertNotEqual(self.f.call(ops[6],(self.action,key)),0)
            tile=self.f.h.alloc(8)
            self.call('x70_stock_action_tile_value',0x268,key,tile)
            badge,number=struct.unpack('<2I',self.f.h.read(tile,8))
            self.assertEqual(badge,0xff0005c7)
            for part in (badge,number):
                self.assertEqual(self.call('ov48b_bitmap_width',part),40)
                self.assertEqual(self.call('ov48b_bitmap_height',part),48)
            caption=self.f.h.alloc(64)
            self.call('action_caption',self.action,key,caption,64)
            self.assertEqual(self.text(caption),'SOFTWARE ND '+name.upper())
        self.assertEqual(self.call('action_key',self.action,count+5),0xffffffff)
        self.assertEqual(self.call('action_allowed',self.action,(32<<16)+6),0)
    def test_remappable_binding_round_trips_all_added_choices(self):
        name=self.f.h.alloc(16,data=b'drive\0')
        action=self.call('x70_qfn_binding_named',name)
        self.assertNotEqual(action,0)
        native=self.f.call(self.native[0],(self.action,))
        self.assertEqual(self.call('action_count',action),native+5)
        node=self.f.get(action+self.layout[4])
        children=self.f.get(node+0x18)
        actual=[self.f.get(children+i*8) for i in range(native+7)]
        self.assertEqual(actual,[0x7ffffffd,*range(native+5),0x7ffffffe])
        for index,value in enumerate(('auto','nd2','nd4','nd8','nd16')):
            key=self.call('action_key',action,native+index)
            expected='software_nd_'+value
            self.assertEqual(self.text(self.call('action_name',action,key)),expected)
            text=self.f.h.alloc(32,data=expected.encode()+b'\0')
            self.assertEqual(self.call('action_named',action,text),key)

if __name__=='__main__':unittest.main()
