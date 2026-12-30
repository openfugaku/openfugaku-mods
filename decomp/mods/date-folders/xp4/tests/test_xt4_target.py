"""date-folders on the X-T4 2.12: declared stock names, libraries and the instructions behind them."""
import json
from pathlib import Path
import struct
import unittest

from tools import firmware_registry as registry
from tools.bringup.locators.corpus import Corpus
from tools import firmware_registry, stock_facts

ROOT = Path(__file__).resolve().parents[5]
MOD = ROOT / 'decomp/mods/date-folders/xp4'
ADDRESSES = stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'mod-stock-addresses.json')
PACKAGE = ROOT / 'decomp/mods/stock/xt4-212.generated.json'


def branch_target(pc, word):
    """The destination of an unconditional BL at pc."""
    if word >> 24 != 0xeb:
        raise AssertionError(f'expected BL at {pc:#x}, got {word:#x}')
    offset = word & 0xffffff
    return pc + 8 + 4 * (offset - ((offset & 0x800000) << 1))


SYMBOLS = {'folder_suffix_read': 0x0126be68, 'calendar_read': 0x011da2b0}


class DateFoldersXt4TargetTests(unittest.TestCase):
    def words(self, address, count):
        try:
            data = Corpus('xt4-212').read(address, 4 * count)
        except (registry.RegistryError, FileNotFoundError) as error:
            self.skipTest(f'xt4-212 mapped bytes are not materialized: {error}')
        return struct.unpack(f'<{count}I', data)

    def test_names_are_declared_and_packaged(self):
        declared = json.loads(ADDRESSES.read_text())['addresses']
        packaged = json.loads(PACKAGE.read_text())['targets']['xt4-212']['symbols']['addresses']
        for name, address in SYMBOLS.items():
            with self.subTest(name=name):
                self.assertEqual(int(declared[name], 0), address)
                self.assertEqual(int(packaged[name], 0), address)

    def test_mod_selects_the_xt4_and_its_libraries_resolve(self):
        from decomp.tools import mod_xp4
        mod = json.loads((MOD / 'mod.json').read_text())
        self.assertIn('xt4-212', mod['targets'])
        resolved = mod_xp4.resolve_libraries([mod], 'xt4-212')
        for library in ('menu-save-data', 'save-data', 'menu', 'settings'):
            with self.subTest(library=library):
                self.assertIn(library, resolved)

    def test_folder_suffix_read_serves_both_card_modules(self):
        address = SYMBOLS['folder_suffix_read']
        words = self.words(address, 8)
        # A null argument is refused; otherwise five characters are copied to it.
        self.assertEqual(words[:5], (0xe92d4800, 0xe28db004, 0xe3500000, 0x0a000004, 0xe3a02005))
        for caller in (0x00e26f44, 0x00e2edc0, 0x00f26f44, 0x00f2edc0, 0x020ee12c):
            with self.subTest(caller=hex(caller)):
                self.assertEqual(branch_target(caller, self.words(caller, 1)[0]), address)

    def test_calendar_read_wraps_the_adjusted_date_reader(self):
        """Two other one-call wrappers (0x024d5054, 0x024d5114) have this shape but call no date reader."""
        address = SYMBOLS['calendar_read']
        wrapper = self.words(address, 4)
        self.assertEqual((wrapper[0], wrapper[1], wrapper[3]), (0xe92d4800, 0xe28db004, 0xe8bd8800))
        reader = branch_target(address + 8, wrapper[2])
        self.assertEqual(reader, 0x011db8f4)
        body = self.words(reader, 12)
        # Keeps the output pointer, asks one predicate and picks one of two readers, as the X-T3's 0x010a8db4 does.
        self.assertEqual((body[2], body[4], body[5]), (0xe1a04000, 0xe3500001, 0x0a000002))
        self.assertEqual((branch_target(reader + 0x1c, body[7]), branch_target(reader + 0x28, body[10])),
                         (0x011db7cc, 0x011db860))


if __name__ == '__main__':
    unittest.main()
