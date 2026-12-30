"""Bound the inactive film copier's per-word work on real compiled ARM."""
from pathlib import Path
import struct
import sys
import unittest
from elftools.elf.elffile import ELFFile

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness


class CopyCostTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('film-sims')
        cls.manifest = modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def test_inactive_copy_is_bounded_and_preserves_descriptor_order(self):
        h = FirmwareHarness(firmware='x70-110', sections=('section4', 'section5'), ram_fixture=(),
            payloads=[(int(r['address'], 16), (self.build/r['file']).read_bytes()) for r in self.manifest['regions']])
        raw = bytes(range(256))*8
        source = h.alloc(len(raw), data=raw)
        destination = h.alloc(len(raw))
        descriptors = h.alloc(24, data=struct.pack('<IIHHIIHH', destination, 0, 256, 0,
                                                  destination+1024, 1024, 256, 0))
        result = h.call(self.symbols['image_registers_read'], (source, descriptors, 2),
                        max_instructions=4000, record_stores=True)
        self.assertTrue(result['returned'], result['failure'])
        self.assertIsNone(result['failure'])
        self.assertEqual(h.read(destination, len(raw)), raw)
        writes = [(a, n) for a, n, value, pc in result['stores'] if destination <= a < destination+len(raw)]
        self.assertEqual(writes, [(destination+i*4, 4) for i in range(512)])
        self.assertLessEqual(result['instructions'], 4000)
