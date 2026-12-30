"""Binding menu declarations follow the selected body's physical notches."""
from pathlib import Path
import re
import tempfile
import unittest

from decomp.mods.lib.bindings.gen_catalog import binding_position_count, generate


class BindingPositionRowsTests(unittest.TestCase):
    def test_only_position_controls_contribute_their_complete_notch_range(self):
        self.assertEqual(binding_position_count([dict(kind='button'),dict(kind='turning')]),0)
        self.assertEqual(binding_position_count([dict(kind='position',keys=list(range(3))),
            dict(kind='button'),dict(kind='position',keys=list(range(23)))]),23)

    def test_generated_body_contract_keeps_every_real_notch_and_no_unreachable_rows(self):
        for firmware,expected in [('x70-110',19),('xe2s-111',19)]:
            with self.subTest(firmware=firmware):
                out=Path('decomp/mods/lib/bindings/out/tests/position-rows')/firmware
                generate(out,firmware)
                text=(out/'bindings_catalog.h').read_text()
                self.assertIn('#define FUJIMOD_BINDING_POSITION_COUNT '+str(expected)+'\n',text)
                macro=next(line for line in text.splitlines()if line.startswith('#define FUJIMOD_BINDING_POSITION_ROWS(X)'))
                self.assertEqual([int(value)for value in re.findall(r'X\((\d+)\)',macro)],list(range(expected)))
                menu_macro=next(line for line in text.splitlines()
                                if line.startswith('#define FUJIMOD_BINDING_MENU_ROWS(X)'))
                self.assertNotRegex(menu_macro,r'\);(?:\s|$)')

    def test_ring_rows_use_the_saved_binding_identity_for_each_action_name(self):
        with tempfile.TemporaryDirectory() as temporary:
            out=Path(temporary)
            generate(out,'x70-110')
            header=(out/'bindings_catalog.h').read_text()
            source=(out/'bindings_catalog.c').read_text()
        self.assertIn('#define FUJIMOD_RING_MOD_ACTIONS FM_MOD_CONTROL_ACTION_COUNT',header)
        self.assertIn('fujimod_ring_action_template',header)
        self.assertNotIn('fujimod_ring_bindings[FUJIMOD_RING_MOD_ACTIONS] =',source)
        runtime=(Path(__file__).resolve().parents[1]/'core/ring.c').read_text()
        self.assertIn('FM_Action_nextAssignable(FM_ACTION_NONE, FM_ASSIGN_CONTROL)',runtime)
        self.assertIn('fujimod_binding_from_name(name)',runtime)


if __name__=='__main__':unittest.main()
