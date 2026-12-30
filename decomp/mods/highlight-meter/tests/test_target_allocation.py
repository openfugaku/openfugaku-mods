"""Selected firmware bounds determine highlight-meter's shared-catalog IDs."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

DIRECTORY = Path(__file__).resolve().parents[1]
ROOT = DIRECTORY.parents[2]
PROVIDER = DIRECTORY.parent / 'lib/exposure/exr2/added-photometry'
from decomp.tools import modassets
from tools import stock_facts

spec = importlib.util.spec_from_file_location('highlight_target_generate', PROVIDER / 'photometry_tables.py')
gen = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gen)

TARGETS = {
    firmware_id: json.loads((ROOT/'decomp/mods/targets'/f'{firmware_id}.json').read_text())
    for firmware_id in ('x70-110', 'xt1-552')
}


class TargetAllocationTests(unittest.TestCase):
    def test_allocations_follow_the_selected_stock_catalog_limits(self):
        x70, _ = gen.catalog_allocation('x70-110')
        xt1, _ = gen.catalog_allocation('xt1-552')
        self.assertEqual(x70, (0xee7, 0xff000721, 8, 8))
        self.assertEqual(xt1, (0xee7, 0xff000c4d, 8, 8))

    def test_target_asset_protocol_preserves_x70_ids_without_raw_selection(self):
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary)/'gen'
            generated = modassets.generate(
                PROVIDER, out, target=TARGETS['x70-110'], selection=('highlight-meter',))
            contribution = json.loads((out/'native-catalog.json').read_text())
            self.assertEqual(contribution['allocation'],
                             dict(text_first=0xee7, bitmap_first=0xff000721))
            self.assertEqual(len(bytes.fromhex(contribution['text']))//66, 3)
            provenance = json.loads((out/'highlight-provenance.json').read_text())
            self.assertEqual(provenance['catalog_firmware_id'], 'x70-110')
            self.assertEqual(provenance['catalog_allocation'], dict(
                text_first=0xee7, bitmap_first=0xff000721,
                text_capacity=8, bitmap_capacity=8))
            self.assertEqual(len(provenance['icons']), 4)
            self.assertEqual(json.loads((out/'asset-selection.json').read_text()),
                             ['highlight-meter'])
            self.assertIn(stock_facts.facts_input('x70-110'), generated['inputs'])

    def test_target_asset_protocol_records_xt1_allocation_and_raw_selection(self):
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary)/'gen'
            generated = modassets.generate(
                PROVIDER, out, target=TARGETS['xt1-552'],
                selection=('highlight-meter', 'raw-exposure'))

            contribution = json.loads((out/'native-catalog.json').read_text())
            self.assertEqual(contribution['allocation'],
                             dict(text_first=0xee7, bitmap_first=0xff000c4d))
            self.assertEqual(len(bytes.fromhex(contribution['text']))//66, 6)
            self.assertEqual([item['resource'] for item in json.loads(
                (out/'highlight-provenance.json').read_text())['icons']],
                list(range(0xff000c4d, 0xff000c55)))
            provenance = json.loads((out/'highlight-provenance.json').read_text())
            self.assertEqual(provenance['catalog_allocation'], dict(
                text_first=0xee7, bitmap_first=0xff000c4d,
                text_capacity=8, bitmap_capacity=8))
            self.assertEqual(json.loads((out/'asset-selection.json').read_text()),
                             ['highlight-meter', 'raw-exposure'])
            self.assertEqual(json.loads((out/'asset-target.json').read_text()),
                             TARGETS['xt1-552'])
            self.assertIn(stock_facts.facts_input('xt1-552'), generated['inputs'])
            self.assertIn('decomp/mods/lib/native_ui.py', generated['inputs'])
            target_inputs = json.loads((out/'target-inputs.json').read_text())
            expected = ('tools/bringup/control_mod.py', stock_facts.facts_input('xt1-552'),
                        'decomp/mods/lib/native_ui.py',
                        'decomp/mods/lib/exposure/exr2/added-photometry/jpeg_source_target.py',
                        'decomp/tools/content_hash_cache.py')
            for key in expected:
                self.assertEqual(target_inputs[key], generated['inputs'][key])
            self.assertTrue(provenance['table_photometry']['reference_fallback'])
            self.assertFalse(any('.tools/firmware/xt1-552/' in key for key in target_inputs))


if __name__ == '__main__':
    unittest.main()
