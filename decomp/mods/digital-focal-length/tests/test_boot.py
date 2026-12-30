"""Host-only checks of the boot guide's native performance-state contract."""
import hashlib
import json
from pathlib import Path
import struct
from types import SimpleNamespace
import unittest
from unittest.mock import Mock

ROOT = Path(__file__).resolve().parents[4]

from fujimod.walkthroughs import discover
from tools import firmware_registry


class BootPerformanceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        guides = discover(Path(__file__).resolve().parents[1] / 'walkthroughs')
        cls.boot = next(item.function for item in guides
                        if item.source.stem == 'boot' and item.name == 'high_performance').__globals__

    def test_commands_map_to_expected_profile_modes_in_verified_stock_table(self):
        mapped = firmware_registry.path(firmware_registry.load('x70-110'), 'mapped')
        manifest = json.loads((mapped / 'manifest.json').read_text())
        section = next(item for item in manifest['sections'] if item['name'] == 'section4')
        data = (ROOT / section['file']).read_bytes()
        self.assertEqual(hashlib.sha256(data).hexdigest(), section['sha256'])
        base = section['address']
        # The stock routine at 0x008b68bc selects a table from this pointer array. Column 0
        # means row index (menu command); column 1 is the first stored word.
        table, = struct.unpack_from('<I', data, 0x00b55580 + 0x160 * 4 - base)
        for on, command in self.boot['PERFORMANCE_COMMAND'].items():
            with self.subTest(on=on):
                profile, = struct.unpack_from('<I', data, table + command * 16 - base)
                self.assertEqual(self.boot['PERFORMANCE_PROFILE'][on], profile)
        self.assertNotEqual(self.boot['PERFORMANCE_PROFILE'][True],
                            self.boot['PERFORMANCE_PROFILE'][False])

    def test_state_reads_one_profile_byte_instead_of_input_settings_word(self):
        board = Mock()
        camera = SimpleNamespace(board=board, symbols={'g_00c9bef0': 0x00c9bef0})
        for value in (0, 2):
            board.read_memory.return_value = bytes([value])
            self.assertEqual(self.boot['performance_state'](camera), value)
            board.read_memory.assert_called_with(0x00c9bfa2, 1)
