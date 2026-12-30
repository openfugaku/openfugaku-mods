"""A binding's action is resolved once by name, without caching early misses."""
import unittest
from elftools.elf.elffile import ELFFile
from . import test_bindings as bindings
from tools.emulator.prepare.harness import FirmwareHarness


class ActionCostTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = bindings.modtest.shared('x70-release')

    def test_early_miss_can_enroll_and_warm_lookup_does_not_search_names(self):
        with (self.build/'mods.elf').open('rb') as stream:
            symbols = {s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        manifest = bindings.modtest.load_manifest(self.build)
        h = FirmwareHarness(firmware='x70-110', sections=('section4', 'section5'), ram_fixture=(),
            payloads=[(int(r['address'],16),(self.build/r['file']).read_bytes()) for r in manifest['regions']])
        resolved, calls = [0xffffffff], []
        h.stub(symbols['FM_Action_find'], lambda context: calls.append(1) or resolved[0],
               label='Explicit provider lookup boundary; no initializers executed')
        entry = symbols['bindings_action']
        first = h.call(entry, (1,))
        self.assertTrue(first['returned'],first['failure'])
        self.assertEqual(first['return_value'],0xffffffff)
        resolved[0] = 0x30000000
        second = h.call(entry, (1,))
        self.assertEqual(second['return_value'],resolved[0])
        warm = h.call(entry, (1,),max_instructions=40)
        self.assertTrue(warm['returned'],warm['failure'])
        self.assertEqual(warm['return_value'],resolved[0])
        self.assertEqual(len(calls),2)
