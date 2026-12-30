"""Authoring checks; these do not qualify native AF behavior or optical focus."""
from pathlib import Path
from types import SimpleNamespace
import struct
import unittest

from fujimod.walkthroughs import discover
from tools.walkthroughs.fixtures import merged_files


DIRECTORY = Path(__file__).resolve().parent


class AFShootingGuideTests(unittest.TestCase):
    def guides(self):
        return {item.name: item.function for item in discover(DIRECTORY)}

    def test_settings_cases_are_actual_preboot_files_and_defaults_have_none(self):
        guides = self.guides()
        self.assertEqual(set(guides), {"defaults", "range_defaults", "range_persistence", "range_hero", "miss_hero", "disabled", "invalid_file", "speed_options", "range_near", "range_far", "miss_hyperfocal"})
        self.assertEqual(merged_files([guides['defaults']]), {})
        disabled = merged_files([guides['disabled']])
        invalid = merged_files([guides['invalid_file']])
        self.assertEqual(set(disabled), {'FUJIMOD/AF.JSN'})
        self.assertIn(b'"stock_policy":0', disabled['FUJIMOD/AF.JSN'])
        self.assertIn(b'"unknown_key":1', invalid['FUJIMOD/AF.JSN'])
        speed = merged_files([guides['speed_options']])
        self.assertIn(b'"pd_far_correction":1', speed['FUJIMOD/AF.JSN'])
        self.assertIn(b'"scan_limit":1', speed['FUJIMOD/AF.JSN'])

    def test_configuration_reads_offsets_and_signed_defaults_from_compiled_schema(self):
        read_config = self.guides()['defaults'].__globals__['config']
        reads = []
        memory = {100: struct.pack('<IiiiIi', 200, -1, 255, -1, 12, 0),
                  200: b'policy_e040\0'.ljust(64, b'\0'),
                  312: struct.pack('<i', 7)}
        def read(address, count, cpu):
            reads.append((address, count))
            return memory[address][:count]
        camera = SimpleNamespace(inventory=SimpleNamespace(manifest={'symbols': [
            {'name': 'af_schema', 'size': 24}]}), symbols={'af_schema': 100, 'af_effective': 300},
            board=SimpleNamespace(read_memory=read))
        self.assertEqual(read_config(camera), {'policy_e040': {'initial': -1, 'value': 7}})
        self.assertEqual(reads, [(100, 24), (200, 64), (312, 4)])


if __name__ == '__main__':
    unittest.main()
