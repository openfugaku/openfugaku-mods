"""DRIVE and live view share the compiled Software ND menu icon."""
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile
ROOT=Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.walkthroughs.inventory import Inventory

class IndicatorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=modtest.runtime('software-nd')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.s={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        cls.s={**Inventory(cls.build).camera_catalog.stock_symbols(),**cls.s}
        cls.f=NativeFixture(cls.build,max_instructions=100_000_000)
    def test_drive_and_live_view_use_the_compiled_svg_icon(self):
        resource=self.f.call(self.s['x70_menu_artwork_icon'],(self.s['software_nd_item'],0xffffffff,1))
        self.assertEqual(resource,self.f.get(self.s['FM_DriveOffer_mode']))
        self.assertEqual(self.f.call(self.s['ov48b_bitmap_width'],(resource,)),40)
        self.assertEqual(self.f.call(self.s['ov48b_bitmap_height'],(resource,)),30)
        self.assertEqual(self.f.call(self.s['ov48b_bitmap_kind'],(resource,)),1)
        data=self.f.call(self.s['ov48b_bitmap_data'],(resource,))
        self.assertEqual(data,self.s['software_nd_semantic_icon_0_data'])
        self.assertEqual(self.f.h.read(data,4),b'GVFF')
        packet=bytearray(92);struct.pack_into('<H',packet,0,0);struct.pack_into('<I',packet,4,0xff0000c3)
        struct.pack_into('<HH',packet,24,36,30)
        seen=[]
        self.f.h.stub(self.s['FM_StockDisplay_next'],lambda cpu:seen.append(cpu.arg(0)) or 0,
                      label='capture rewritten live-view packet')
        self.f.call(self.s['FM_StockDisplay_sequenceIcon'],
                    (self.f.h.alloc(92,data=bytes(packet)),resource,0))
        rewritten=seen[0]
        self.assertEqual(self.f.get(rewritten+4),resource)
        self.assertEqual(self.f.h.read(rewritten+24,4),struct.pack('<HH',40,30))
if __name__=='__main__':unittest.main()
