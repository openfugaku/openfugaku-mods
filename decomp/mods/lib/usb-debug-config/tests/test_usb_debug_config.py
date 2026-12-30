"""Run the target-selected USB-debug configuration API against stock code."""
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[5]

from decomp.mods.lib.tests import modtest  # noqa: E402
from emulator.boards.boot_profile import resolve_boot  # noqa: E402
from tools.emulator.prepare.harness import FirmwareHarness  # noqa: E402
from decomp.tools import mod_port  # noqa: E402


REMAPPED_PAIRS = {
    'x70-110': (0x00945318, 0x009454c0),
    'xe2-411': (0x009446ac, 0x00944898),
    'xe2s-111': (0x009447b0, 0x0094499c),
    'xt10-131': (0x00944594, 0x00944780),
    'x100t-111': (0x00947ad0, 0x00947c78),
}


class UsbDebugConfigTests(unittest.TestCase):
    def test_remapped_backend_only_selects_identical_cfgdata_pairs(self):
        for target_name, (reader, writer) in REMAPPED_PAIRS.items():
            with self.subTest(target=target_name):
                target, _, rows, _ = mod_port.load_target(target_name)
                for name, reference, address in (
                        ('read_cfgdata_byte', 0x00945318, reader),
                        ('write_cfgdata_byte_ram', 0x009454c0, writer)):
                    row = rows[name]
                    self.assertEqual(row['tier'], 'identical', row)
                    self.assertEqual(int(row['x70_address'], 0), reference, row)
                    self.assertEqual(int(row['other_address'], 0), address, row)
                libraries = modtest.mod.resolve_libs(
                    [modtest.mod.load_mod('usb-debug')], target=target,
                )
                selected = {item['library'] for item in libraries}
                self.assertIn('camera-config/camera/remapped', selected)
                self.assertNotIn('camera-config/exr2', selected)

        target, _, _, _ = mod_port.load_target('xt1-552')
        libraries = modtest.mod.resolve_libs(
            [modtest.mod.load_mod('usb-debug')], target=target,
        )
        selected = {item['library'] for item in libraries}
        self.assertIn('camera-config/exr2', selected)
        self.assertNotIn('camera-config/camera/remapped', selected)

    def test_xe2_uses_stock_cfgdata_access_and_flushes_only_the_debug_byte(self):
        target = 'xe2-411'
        build = modtest.shared('xe2-411-tests')
        manifest = modtest.load_manifest(build)
        payloads = tuple((int(region['address'], 16), (build / region['file']).read_bytes())
                         for region in manifest['regions'])
        with (build / 'mods.elf').open('rb') as stream:
            symbols = {symbol.name: int(symbol['st_value']) for symbol in
                       ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
        profile = resolve_boot(target, overlays=())
        harness = FirmwareHarness(profile=profile, sections=('stream-0016025c', 'stream-0032025c'),
                                  ram_fixture=(), payloads=payloads, fetch_guard=True)
        self.addCleanup(harness.board.close)

        storage_writes = []

        def storage_write(context):
            storage_writes.append(tuple(context.reg(name) for name in ('r0', 'r1', 'r2')))
            return 0

        storage_writer, flush = 0x0094c16c, 0x00944e58
        harness.stub(storage_writer, storage_write,
                     label='CFGDATA storage boundary; stubbed, no persistence claim')
        cfgdata = bytearray(0x100)
        cfgdata[0xf6:0xf9] = b'\x39\xa6\x5c'
        buffer = harness.alloc(len(cfgdata), data=cfgdata)
        harness.load_ram(((0x00bfd92c, struct.pack('<I', buffer)),))
        reader, writer = REMAPPED_PAIRS[target]

        def call(symbol, *args):
            result = harness.call(symbols[symbol], args, max_instructions=2000, coverage=True)
            self.assertTrue(result['returned'], result)
            self.assertIsNone(result['failure'], result)
            return result

        def check_read(expected):
            result = call('FM_UsbDebug_read')
            self.assertEqual(result['return_value'], expected)
            self.assertIn(reader, result['executed'])

        check_read(0xa6)
        self.assertEqual(storage_writes, [])
        for enabled in (0, 1):
            with self.subTest(enabled=enabled):
                applied = call('FM_UsbDebug_apply', enabled)
                self.assertIn(writer, applied['executed'])
                self.assertIn(flush, applied['executed'])
                self.assertEqual(storage_writes, [(buffer + 0xf7, 0xf7, 1)] * (enabled + 1))
                cfgdata[0xf7] = enabled
                self.assertEqual(harness.read(buffer, len(cfgdata)), cfgdata)
                check_read(enabled)

        for enabled in (1, 2):
            with self.subTest(unchanged_or_invalid=enabled):
                result = call('FM_UsbDebug_apply', enabled)
                self.assertNotIn(writer, result['executed'])
                self.assertNotIn(flush, result['executed'])
                self.assertEqual(len(storage_writes), 2)
                self.assertEqual(harness.read(buffer, len(cfgdata)), cfgdata)


if __name__ == '__main__':
    unittest.main()
