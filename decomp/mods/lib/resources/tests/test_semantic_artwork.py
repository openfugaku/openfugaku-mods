"""Native resources keep menu option artwork independent of Q value artwork."""
import json
from pathlib import Path
import unittest
from elftools.elf.elffile import ELFFile
LIB=Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture


class SemanticArtworkTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB / 'tests/semantic-artwork-fixture')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
    def setUp(self):
        self.f=NativeFixture(self.build)
        self.assertEqual(self.f.get(self.symbols['artwork_status']),0)
    def call(self,name,*args):return self.f.call(self.symbols[name],args)
    def test_optional_menu_option_icon_indents_only_its_own_caption(self):
        owner=self.symbols['artwork_setting']
        for index,indent in ((0,49),(1,0)):
            resource=self.call('x70_menu_choice_resource',owner,index)
            self.assertEqual(int.from_bytes(self.f.h.read(resource+16,2),'little'),indent)
            icon=self.call('x70_menu_artwork_icon',owner,index,1)
            self.assertEqual(self.f.get(resource+12),icon)
            self.assertEqual(bool(icon),index==0)
            self.assertEqual(self.call('x70_action_resource_artwork',icon),icon)
            self.assertEqual(self.call('x70_action_resource_artwork',resource),icon)
            self.assertNotEqual(self.call('x70_menu_artwork_find',owner,index,1),0)
    def test_q_value_uses_its_own_artwork_and_never_the_menu_option_icon(self):
        owner=self.symbols['artwork_setting'];value=self.f.h.alloc(8)
        for index in range(2):
            self.call('x70_menu_qtile_value',owner,index,value)
            q=self.call('x70_menu_artwork_icon',owner,index,2)
            self.assertEqual(self.f.get(value),q)
            self.assertEqual(self.f.get(value+4),0)
            self.assertEqual(self.f.get(q+12),0) # Q text has no menu icon.
            self.assertNotEqual(q,self.call('x70_menu_artwork_icon',owner,index,1))
            self.assertEqual(self.f.get(q+24),96) # Q-specific text fitting.


if __name__=='__main__':unittest.main()
