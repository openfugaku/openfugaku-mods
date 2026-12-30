"""Run a Clay list-page layout as compiled ARM and check its render commands."""
from pathlib import Path
import struct
import unittest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests import shared_words
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
from elftools.elf.elffile import ELFFile

RECTANGLE, TEXT = 1, 3   # Clay_RenderCommandType


class ClayTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB/'tests/probe')
        cls.manifest = modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def test_list_page_commands(self):
        m = self.manifest
        h = FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0', 'section4', 'section5', 'overlay48'), ram_fixture=(),
            payloads=[(int(r['address'], 16), (self.build/r['file']).read_bytes()) for r in m['regions']],
            patches=shared_words.patches(m['words'], ('kernel0', 'section4', 'section5', 'overlay48')),
            fetch_guard=True)
        r = h.call(self.symbols['clay_probe_layout_run'], (), max_instructions=5_000_000,
                   registers={'cpacr': 0xf << 20, 'fpexc': 1 << 30})   # stock tasks run with VFP on
        self.assertTrue(r['returned'], r)
        self.assertIsNone(r['failure'], r)
        count = r['return_value']
        size, type_offset, array_offset = struct.unpack('<3I', h.read(self.symbols['clay_probe_command_layout'], 12))
        array = struct.unpack('<I', h.read(self.symbols['clay_probe_commands'] + array_offset, 4))[0]
        commands = []
        for i in range(count):
            raw = h.read(array + i * size, size)
            commands.append((struct.unpack_from('<4f', raw), raw[type_offset]))
        # The page, then a rounded row rectangle and its label for each row.
        self.assertEqual([kind for _, kind in commands], [RECTANGLE] + [RECTANGLE, TEXT] * 4)
        self.assertEqual(commands[0][0], (0.0, 0.0, 720.0, 480.0))
        for i in range(4):
            x, y, width, height = commands[1 + 2 * i][0]
            self.assertEqual((x, y, width, height), (16.0, 16.0 + 52.0 * i, 688.0, 48.0))
            self.assertEqual(commands[2 + 2 * i][0][:2], (32.0, 28.0 + 52.0 * i))


if __name__ == '__main__':
    unittest.main()
