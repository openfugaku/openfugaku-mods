"""The declared menu action executes stock cfgdata access in the Rust harness.

NativeFixture declares its captured cfgdata RAM, patches and compiled payload;
no callee stubs, USB operations or configuration storage writes are used.
"""
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile

MOD = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.film_sim_recipes import fixture_cfg

# ARM32 prefixes from fm_action.h, ending before FM_Action.label and the
# inline text in FM_ActionOption.caption.
ACTION_HEADER = struct.Struct('<I??2xiI')
OPTION_HEADER = struct.Struct('<I?3xI')


class UsbDebugTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime('usb-debug')
        with (cls.build / 'mods.elf').open('rb') as stream:
            cls.symbols = {s.name: s['st_value'] for s in
                           ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        self.f = NativeFixture(self.build)
        self.config = 0x42068000  # NativeFixture's declared cfgdata mirror
        name = b'usb_debug\0'
        address = self.f.h.alloc(len(name), data=name)
        self.action = self.f.call(self.symbols['FM_Action_find'], (address,))
        self.assertNotEqual(self.action, 0xffffffff)

    def call(self, name, *args):
        return self.f.call(self.symbols[name], (self.action, *args))

    def choice_state(self):
        self.assertEqual(self.call('FM_Action_get', self.f.out), 0)
        _, _, _, count, current = ACTION_HEADER.unpack(
            self.f.h.read(self.f.out, ACTION_HEADER.size))
        return count, current

    def test_reads_actual_flag_including_non_boolean_values_without_writes(self):
        self.assertEqual(self.choice_state()[0], 2)
        for value in range(256):
            self.f.h.write(self.config + 0xf7, bytes([value]))
            self.assertEqual(self.choice_state()[1], int(value != 0))
            self.assertEqual(self.f.h.read(self.config + 0xf7, 1), bytes([value]))

    def test_apply_changes_only_flag_and_rejects_invalid_choices(self):
        original = self.f.h.read(self.config, 0x420000)
        for index in (1, 0, 1, 0):
            self.assertEqual(self.call('FM_Action_apply', index), 0)
            expected = original[:0xf7] + bytes([index]) + original[0xf8:]
            self.assertEqual(self.f.h.read(self.config, len(original)), expected)
            self.assertEqual(self.choice_state()[1], index)
        for index in (2, 255, 0xffffffff):
            self.assertEqual(self.call('FM_Action_apply', index), 1)
            self.assertEqual(self.choice_state()[1], 0)

    def test_menu_registration_leaves_boot_flag_alone(self):
        # The shared menu binding has an early init, but this mod has none.
        manifest = modtest.load_manifest(self.build)
        self.assertIn('usb_debug_item', self.symbols)
        self.assertFalse(any(i['mod'] == 'usb-debug' for i in manifest.get('inits', [])))
        captured = fixture_cfg()
        self.assertEqual(self.f.h.read(self.config, len(captured)), captured)
        for index, caption in enumerate((b'OFF\0', b'ON\0')):
            self.assertEqual(self.call('FM_Action_getOption', index, self.f.out), 0)
            header = self.f.h.read(self.f.out, OPTION_HEADER.size)
            self.assertEqual(OPTION_HEADER.unpack(header), (index, True, 0))
            self.assertEqual(self.f.h.read(self.f.out + OPTION_HEADER.size, len(caption)), caption)


if __name__ == '__main__':
    unittest.main()
