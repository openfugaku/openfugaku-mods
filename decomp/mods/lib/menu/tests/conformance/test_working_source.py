"""The test source is the live checkout; no files or source versions are copied."""
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch
from decomp.mods.lib.menu.tests.conformance.working_source import WorkingSource


class WorkingSourceTests(unittest.TestCase):
    def test_dirty_and_untracked_sources_are_used_in_place(self):
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary);script=root/'example.py'
            script.write_text("print('first')")
            with patch('decomp.mods.lib.menu.tests.conformance.working_source.subprocess.check_output',return_value='head\n'):
                source=WorkingSource(root)
            self.assertEqual(source.root,root.resolve())
            self.assertEqual(sorted(p.name for p in root.iterdir()),['example.py'])
            script.write_text("print('current checkout')")
            result=subprocess.run(source.command(script),cwd=root,env=source.environment(),capture_output=True,text=True,check=True)
            self.assertEqual(result.stdout.strip(),'current checkout')
            self.assertEqual(sorted(p.name for p in root.iterdir()),['example.py'])
            self.assertNotIn('SYMBOL_HEAD',source.command(script)[2])

    def test_environment_uses_current_tree(self):
        with patch('decomp.mods.lib.menu.tests.conformance.working_source.subprocess.check_output',return_value='head\n'):
            source=WorkingSource(Path.cwd())
        self.assertEqual(source.provenance['mode'],'working-checkout')
        self.assertIn(str(source.root),source.environment()['PYTHONPATH'])


if __name__=='__main__':unittest.main()
