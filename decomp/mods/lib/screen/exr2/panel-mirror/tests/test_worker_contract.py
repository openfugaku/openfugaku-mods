"""Focused static checks for the candidate HDMI worker contract."""
from contextlib import contextmanager
import hashlib
import importlib.util
import json
import struct
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

REPO_ROOT = Path(__file__).resolve().parents[7]

from tools.bringup.locators.firmware_image import FirmwareImage

from decomp.mods.lib.screen.exr2.panel_mirror import worker_contract

GENERATOR_PATH = REPO_ROOT / 'decomp/mods/lib/screen/exr2/panel-mirror/generate.py'
generator_spec = importlib.util.spec_from_file_location('hdmi_rec_generate', GENERATOR_PATH)
generator = importlib.util.module_from_spec(generator_spec)
generator_spec.loader.exec_module(generator)


@contextmanager
def changed_word(view, address, word):
    original = view.read
    replacement = struct.pack('<I', word)

    def read(start, size):
        data = bytearray(original(start, size))
        for offset, value in enumerate(replacement):
            if start <= address + offset < start + size:
                data[address + offset - start] = value
        return bytes(data)

    view.read = read
    try:
        yield
    finally:
        view.read = original


class WorkerContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with patch.object(worker_contract.mod_symbols.family_corpus, 'open_index',
                             side_effect=AssertionError('ordinary map opened family index')):
            cls.proofs = {
                firmware: worker_contract.qualify(firmware)
                for firmware in worker_contract.FIRMWARE_PINS
            }

    def test_all_three_firmware_bodies_use_checked_target_or_source_identity(self):
        for firmware, proof in self.proofs.items():
            with self.subTest(firmware=firmware):
                self.assertEqual(proof['firmware_sha256'],
                    worker_contract.FIRMWARE_PINS[firmware]['firmware_sha256'])
                for name, body in proof['ordinary_maps'].items():
                    self.assertEqual(body['mapping']['kind'], 'function')
                    self.assertEqual(body['mapping']['unit'], 'main')
                    self.assertIn(body['mapping']['grade'], worker_contract.MAPPING_GRADES)
                    self.assertEqual(body['body']['sha256'],
                        worker_contract.FIRMWARE_PINS[firmware]['functions'][name][2])
                self.assertEqual(proof['descriptor_abi']['size'], 28)
                self.assertEqual(proof['channel_99']['interface_id'], 1)
                self.assertEqual(proof['interface_binding']['slot0_source'],
                                 'dispatch_primary_core_image.interface')
                self.assertEqual(proof['startup_allocator']['minimum_automatic_id'], 112)
                self.assertEqual(proof['call_relationships']['functions']['dispatch_startup_create_task']['computed'][0]['limit'],
                                 'callee remains unresolved')
                self.assertEqual(proof['separate_caller_census']['receipt_sha256'],
                    worker_contract.CALLER_CENSUS_RECEIPT_SHA256)

    def test_descriptor_values_are_pinned(self):
        follow = (REPO_ROOT / 'decomp/mods/lib/screen/exr2/panel-mirror/follow.c').read_text()
        with self.assertRaisesRegex(ValueError, 'descriptor values changed'):
            worker_contract.validate_descriptor_source(
                follow.replace('99, "hdmi_follow"', '100, "hdmi_follow"'))
        with self.assertRaisesRegex(ValueError, 'submit this descriptor once'):
            worker_contract.validate_descriptor_source(
                follow.replace('x70_task_create(&follow_task, &task);',
                               'x70_task_create(&follow_task, &task);\n    x70_task_create(&follow_task, &task);'))

    def test_changed_complete_function_bytes_are_rejected(self):
        firmware = 'xe2-411'
        address, _, _ = worker_contract.FIRMWARE_PINS[firmware]['functions'][
            'dispatch_create_task']
        image = FirmwareImage(firmware)
        original = image.words(address, 1)[0]
        with changed_word(image, address, original ^ 1), \
                self.assertRaisesRegex(ValueError, 'complete body SHA-256'):
            worker_contract.qualify(firmware, target_image=image)

    def test_changed_channel_99_cpu_entry_is_rejected(self):
        firmware = 'xe2s-111'
        base, _, _ = worker_contract.FIRMWARE_PINS[firmware]['channel_table']
        entry = base + worker_contract.CHANNEL_INDEX * 4
        image = FirmwareImage(firmware)
        original = image.words(entry, 1)[0]
        with changed_word(image, entry, original ^ 1), \
                self.assertRaisesRegex(ValueError, 'channel-interface table SHA-256'):
            worker_contract.qualify(firmware, target_image=image)

    def test_changed_interface_root_is_rejected(self):
        firmware = 'xe2-411'
        address, _, _ = worker_contract.FIRMWARE_PINS[firmware]['functions'][
            'dispatch_initialize_interfaces']
        image = FirmwareImage(firmware)
        # The MOVT at entry+0x0c supplies the interface-slot table's high half.
        site = address + 0x0c
        original = image.words(site, 1)[0]
        with changed_word(image, site, original ^ (1 << 16)), \
                self.assertRaisesRegex(ValueError, 'complete body SHA-256'):
            worker_contract.qualify(firmware, target_image=image)

    def test_noncanonical_source_root_is_rejected(self):
        symbols = worker_contract.mod_symbols.build.read_symbols('app')
        wrong = dict(symbols)
        wrong['dispatch_create_task'] += 4
        with self.assertRaisesRegex(ValueError, 'Canonical X70 source root changed'):
            worker_contract.qualify('xe2-411', canonical_source=wrong)

    def test_ordinary_mapping_row_must_match_the_pinned_function(self):
        firmware = 'xe2-411'
        rows, receipt = worker_contract._ordinary_map(firmware)
        changed = {name: dict(row) for name, row in rows.items()}
        changed['dispatch_create_task']['other_address'] = '0x009d1b48'
        with patch.object(worker_contract, '_ordinary_map', return_value=(changed, receipt)):
            with self.assertRaisesRegex(ValueError, 'target address differs'):
                worker_contract.qualify(firmware)

    def test_call_table_must_match_direct_and_computed_call_bytes(self):
        firmware = 'xe2-411'
        image = FirmwareImage(firmware)
        pins = worker_contract.FIRMWARE_PINS[firmware]['functions']
        functions = {}
        for name in worker_contract.SYMBOLS:
            _, code = worker_contract._full_body(image, name, firmware)
            functions[name] = (pins[name][0], code)
        rows = worker_contract._call_rows(functions)
        changed = [dict(row) for row in rows]
        direct = next(row for row in changed
                      if row['caller'] == f"{pins['dispatch_create_task'][0]:08x}"
                      and row['target'])
        direct['target'] = f"{int(direct['target'], 16) + 4:08x}"
        with self.assertRaisesRegex(ValueError, 'direct call row disagrees'):
            worker_contract._check_call_relationships(image, functions, rows=changed)
        changed = [dict(row) for row in rows]
        computed = next(row for row in changed
                        if row['caller'] == f"{pins['dispatch_startup_create_task'][0]:08x}"
                        and not row['target'])
        computed['target'] = f"{pins['dispatch_create_task'][0]:08x}"
        with self.assertRaisesRegex(ValueError, 'computed call row disagrees'):
            worker_contract._check_call_relationships(image, functions, rows=changed)

    def test_selected_corpus_body_extent_must_be_complete(self):
        firmware = 'xe2-411'
        image = FirmwareImage(firmware)
        original = image.function_ranges
        image.function_ranges = lambda address: ((address, address + 4),)
        with self.assertRaisesRegex(ValueError, 'complete reviewed body range'):
            worker_contract.qualify(firmware, target_image=image)
        image.function_ranges = original

    def test_contract_failure_refuses_generator_proof(self):
        with patch.object(worker_contract, 'qualify', side_effect=ValueError('changed worker body')):
            with self.assertRaisesRegex(generator.StockInputError,
                                        'worker contract refused: changed worker body'):
                generator._worker_contract_proof('xe2-411')

    def test_generated_proof_uses_checked_map_and_corpus_without_family_index(self):
        with patch.object(worker_contract.mod_symbols.family_corpus, 'open_index',
                             side_effect=AssertionError('ordinary map opened family index')):
            inputs = generator._input_snapshot('xe2-411')
            worker_proof = generator._worker_contract_proof('xe2-411')
            proof = generator._proof('xe2-411', generator._load_assets())
        self.assertEqual(worker_proof['ordinary_maps'], self.proofs['xe2-411']['ordinary_maps'])
        self.assertEqual(proof['worker_contract'], worker_proof)
        self.assertNotIn('.tools/corpus/families.sqlite', inputs)
        self.assertFalse(any(name.endswith('families.sqlite@generation') for name in inputs))
        expected = (
            'decomp/mods/lib/screen/exr2/panel-mirror/worker_contract.py',
            'decomp/tools/mod_symbols.py', 'decomp/tools/stock_code.py',
            'tools/bringup/locators/firmware_image.py',
        )
        for path in expected:
            with self.subTest(path=path):
                self.assertIn(path, inputs)
                self.assertEqual(inputs[path], hashlib.sha256((REPO_ROOT / path).read_bytes()).hexdigest())
        self.assertFalse(any('.tools/corpus' in name for name in inputs))
        map_path = worker_proof['ordinary_maps']['dispatch_create_task']['resolution']['path']
        self.assertEqual(inputs[map_path], worker_proof['ordinary_maps']['dispatch_create_task']['resolution']['sha256'])

        with tempfile.TemporaryDirectory() as directory:
            with patch.object(generator, '_proof', return_value=proof), \
                    patch.object(generator, '_input_snapshot', return_value=inputs):
                generator.generate(directory, 'xe2-411')
            generated = json.loads((Path(directory) / 'hdmi_rec_abi.generated.json').read_text())
        self.assertEqual(generated['worker_contract'], worker_proof)
        self.assertEqual(generated['inputs'], inputs)


if __name__ == '__main__':
    unittest.main()
