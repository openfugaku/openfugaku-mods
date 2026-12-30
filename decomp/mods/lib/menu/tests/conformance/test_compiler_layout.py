"""Actual ARM offsetof regression; modified headers stay in private scratch."""
from pathlib import Path
import json
import os
import tempfile
import unittest
from unittest.mock import patch
import pytest
from tools.sd_v2_build import SettingsCodecsRequest
from decomp.mods.lib.menu.tests.conformance.compiler_layout import compile_layout,field
from decomp.mods.lib.menu.tests.conformance.checks import configure,member
from decomp.tools.ninja_audit import ENV

ROOT=Path(__file__).resolve().parents[6]


@pytest.mark.ninja_build(SettingsCodecsRequest())
class CompilerLayoutTests(unittest.TestCase):
    def test_tampered_report_is_repaired_without_a_build(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch=Path(temporary)
            original=compile_layout(ROOT,scratch)
            path=scratch/'contract.json';corrupt=json.loads(path.read_text())
            corrupt['layout']['structs']['item']['fields']['page']['offset']=0
            path.write_text(json.dumps(corrupt))
            audit=scratch/'warm-audit';audit.mkdir()
            with patch.dict(os.environ,{ENV:str(audit)}):
                self.assertEqual(compile_layout(ROOT,scratch),original)
                self.assertEqual(compile_layout(ROOT,scratch/'second-report'),original)
            self.assertEqual(json.loads(path.read_text()),original)
            self.assertFalse(list(audit.glob('edge.*')))

    def test_retired_setting_changes_page_offset_without_a_reader_constant(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch=Path(temporary)
            headers=scratch/'headers';headers.mkdir()
            audit=scratch/'header-edit-audit';audit.mkdir()
            header=headers/'x70_menu.h'
            text=(ROOT/'decomp/mods/lib/menu/include/x70_menu.h').read_text()
            header.write_text(text)
            original=compile_layout(ROOT,scratch/'original',header_directory=headers)
            self.assertIn('absolute:'+str(header.resolve()),original['headers'])
            needle='    const struct x70_menu_page *page;'
            self.assertEqual(text.count(needle),1)
            header.write_text(text.replace(needle,'    unsigned int retired_setting;\n'+needle))
            with patch.dict(os.environ,{ENV:str(audit)}):
                shifted=compile_layout(ROOT,scratch/'shifted',header_directory=headers)['layout']
            edges=[json.loads(record.read_text()) for record in audit.glob('edge.*')]
            self.assertEqual(len(edges),2)
            self.assertEqual(sorted(Path(name).name for edge in edges for name in edge),
                             ['contract.json','contract.o','headers.d'])
            original=original['layout']
            old=field(original,'item','page');new=field(shifted,'item','page')
            self.assertEqual(new['offset']-old['offset'],original['word_bytes'])
            memory=bytearray(shifted['structs']['item']['bytes'])
            memory[old['offset']:old['offset']+old['bytes']]=(0x1234).to_bytes(old['bytes'],'little')
            memory[new['offset']:new['offset']+new['bytes']]=(0x5678).to_bytes(new['bytes'],'little')
            class Board:
                def read_memory(self,address,size,core):return memory[address:address+size]
            try:
                configure(shifted)
                self.assertEqual(member(Board(),0,'item','page'),0x5678)
            finally:configure(original)


if __name__=='__main__':unittest.main()
