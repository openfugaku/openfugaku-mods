"""The X-T30 2.01 target publishes what usb-debug needs to link.

The menu keeps the X70-compatible frontend (lib/usb-debug-menu's xp4 section) and the
configuration byte uses the located RAM-only reader/writer pair
(lib/camera-config, SYMBOLS.md). This checks the target-side half that the link
depends on: the selection and both stock symbol rows. It compiles nothing, and neither
the camera nor the emulator runs.
"""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[4]


class UsbDebugXt30SelectionTests(unittest.TestCase):
    def test_config_library_selects_the_xp4_body(self):
        from decomp.tools import mod_xp4
        resolved = mod_xp4.resolve_libraries([dict(libs=['usb-debug-menu'])], 'xt30-201')
        self.assertEqual(resolved['usb-debug-setting']['libs'], ['camera-config'])
        self.assertEqual(resolved['camera-config']['libs'], [
            'camera-config/camera', 'camera-config/camera/remapped', 'camera-config/camera/ram-only', 'libc'])
        self.assertNotIn('camera-config/camera/persistent', resolved)
        self.assertEqual(resolved['camera-config/camera']['sources'], ['config.c'])

    def test_menu_library_selects_the_x70_frontend(self):
        from decomp.tools import mod_xp4
        resolved = mod_xp4.resolve_libraries([dict(libs=['usb-debug-menu'])], 'xt30-201')
        self.assertEqual(resolved['usb-debug-menu']['libs'], ['usb-debug-menu-x70'])
        self.assertEqual(resolved['usb-debug-menu-x70']['libs'],
                         ['dev-tools', 'usb-debug-setting'])

    def test_target_publishes_the_located_cfgdata_pair(self):
        from decomp.tools import mod_port
        _, _, rows, _ = mod_port.load_target('xt30-201')
        for name, address in (('read_cfgdata_byte', 0x0110ca98),
                              ('write_cfgdata_byte_ram', 0x0110cc4c)):
            with self.subTest(symbol=name):
                row = rows[name]
                self.assertEqual(row['kind'], 'function', row)
                self.assertEqual(int(row['other_address'], 0), address, row)


if __name__ == '__main__':
    unittest.main()
