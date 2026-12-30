"""The GFX100S 2.13 target binds usb-debug to the RAM-only XP4 CFGDATA backend.

The menu uses the shared X70-compatible XP4 frontend (lib/usb-debug-menu ->
usb-debug-menu-x70 -> dev-tools) and the configuration byte uses the RAM-only
reader/writer pair (lib/camera-config, never
calling configuration_flush_storage).
"""
import json
from pathlib import Path
import unittest
from tools import firmware_registry, stock_facts

ROOT = Path(__file__).resolve().parents[4]


class UsbDebugGfx100sSelectionTests(unittest.TestCase):
    def test_config_library_selects_ram_only_xp4_body(self):
        from decomp.tools import mod_xp4
        resolved = mod_xp4.resolve_libraries([dict(libs=['usb-debug-menu'])], 'gfx100s-213')
        self.assertEqual(resolved['usb-debug-setting']['libs'], ['camera-config'])
        self.assertEqual(resolved['camera-config']['libs'], [
            'camera-config/camera', 'camera-config/camera/remapped', 'camera-config/camera/ram-only', 'libc'])
        self.assertNotIn('camera-config/camera/persistent', resolved)
        self.assertEqual(resolved['camera-config/camera']['sources'], ['config.c'])

    def test_menu_library_selects_the_x70_frontend(self):
        from decomp.tools import mod_xp4
        resolved = mod_xp4.resolve_libraries([dict(libs=['usb-debug-menu'])], 'gfx100s-213')
        self.assertEqual(resolved['usb-debug-menu']['libs'], ['usb-debug-menu-x70'])
        self.assertEqual(resolved['usb-debug-menu-x70']['libs'],
                         ['dev-tools', 'usb-debug-setting'])

    def test_target_and_facts_publish_the_verified_cfgdata_pair(self):
        from decomp.tools import mod_stock_package
        target = json.loads((ROOT / 'decomp/mods/targets/gfx100s-213.json').read_text(encoding='utf-8'))
        symbols = mod_stock_package.address_declarations(ROOT, target)
        facts = json.loads(stock_facts.firmware_file(firmware_registry.load('gfx100s-213'), 'facts.json').read_text(encoding='utf-8'))['facts']
        mod_symbols = facts['mod_symbols']['value']['symbols']
        for name, address in (('read_cfgdata_byte', 0x0129d2d8),
                              ('write_cfgdata_byte_ram', 0x0129d48c)):
            with self.subTest(symbol=name):
                self.assertEqual(int(symbols[name], 0), address)
                self.assertEqual(mod_symbols[name]['address'], address)
                self.assertEqual(mod_symbols[name]['kind'], 'function')
                self.assertEqual(mod_symbols[name]['grade'], 'identical')
        self.assertNotIn('configuration_flush_storage', symbols)
        self.assertEqual(facts['debug_gate']['value'], 0xf7)


if __name__ == '__main__':
    unittest.main()
