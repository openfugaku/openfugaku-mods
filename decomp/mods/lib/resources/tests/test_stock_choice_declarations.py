"""Mandatory persistence fields, compiled metadata and bypass rejection."""
from pathlib import Path
import subprocess
import unittest

LIB=Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.tools.mod import ModError
from decomp.tools.ninja_graph import write_if_changed


class StockChoiceDeclarations(unittest.TestCase):
    def test_registration_cannot_bypass_persistent_declarations_even_with_allow_raw(self):
        for text in ('int x70_stock_choice_override_register(void);',
                     'struct x70_stock_choice_override choice={0};',
                     'void init(void) { x70_stock_choice_enroll(&choice); }',
                     'static const struct x70_persistent_stock_choice choice={0};'):
            with self.subTest(text=text):
                self.assertTrue(modtest.mod.lint_stock_choices(LIB/'tests/bypass.c',text))
        self.assertFalse(modtest.mod.lint_stock_choices(LIB/'tests/valid.c',
            'X70_STOCK_CHOICE(choice,400,6,"image_quality",names,.current=current,.apply=apply,.clear=clear);'))

    def compile(self,declaration):
        modtest.require_toolchain()
        return subprocess.run([modtest.mod.build.CC,'-x','c','-std=gnu99','-fsyntax-only',
            '-I'+str(LIB/'include'),'-I'+str(modtest.MODS/'include'),'-'],
            input='#include "x70_mod_settings.h"\nstatic unsigned int current(void *p){return 0;}\n'
                'static void apply(void *p,unsigned int k){}\n'
                'static const char *const names[]={"ultra_fine"};\n'+declaration,
            text=True,capture_output=True)

    def test_omitted_key_or_names_and_empty_names_fail_compilation(self):
        valid='X70_STOCK_CHOICE(choice,400,6,"image_quality",names,.current=current,.apply=apply,.clear=apply);'
        self.assertEqual(self.compile(valid).returncode,0)
        for declaration in (
            'X70_STOCK_CHOICE(choice,400,6);',
            'X70_STOCK_CHOICE(choice,400,6,"",names,.current=current,.apply=apply,.clear=apply);',
            'X70_STOCK_CHOICE(choice,400,6,"image_quality",missing,.current=current,.apply=apply,.clear=apply);',
            'static const char *const *pointer=names;\n'+valid.replace(',names,',',pointer,')):
            with self.subTest(declaration=declaration):
                self.assertNotEqual(self.compile(declaration).returncode,0)


if __name__=='__main__':unittest.main()
