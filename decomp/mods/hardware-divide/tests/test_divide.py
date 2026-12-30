"""hardware-divide: stock and modded __aeabi_uldivmod agree on every result register."""
from pathlib import Path
import random
import unittest

LIB = Path(__file__).resolve().parents[2]/'lib'
from decomp.mods.lib.tests import modtest
from emulator.boards.boot_profile import resolve_boot
from tools.emulator.prepare.harness import FirmwareHarness

MOD = Path(__file__).resolve().parents[1]
HARNESS = {
    'x70-110': dict(firmware='x70-110', sections=('kernel0', 'kernel1', 'section4', 'section5')),
}


def harness(target, **options):
    settings = dict(HARNESS[target])
    if settings.pop('rec_hardware', False):
        settings['profile'] = resolve_boot(target, overlays=())
    return FirmwareHarness(ram_fixture=(), **settings, **options)
MASK64 = (1 << 64) - 1


def cases():
    edges = [0, 1, 2, 3, 7, 10, 100, 0xffff, 0x10000, 0x7fffffff, 0x80000000, 0xfffffffe, 0xffffffff]
    pairs = [(n, d) for n in edges for d in edges]
    pairs += [(0, 0), (5, 0), (1 << 32, 0), (1 << 40, 3), (MASK64, 1), (MASK64, 1 << 32), (12345, 1 << 33)]
    rng = random.Random(20261108)
    pairs += [(rng.getrandbits(32), rng.getrandbits(rng.choice((1, 8, 16, 24, 32))) or 1) for _ in range(400)]
    pairs += [(rng.getrandbits(64), rng.getrandbits(rng.choice((16, 32, 48, 64)))) for _ in range(100)]
    return pairs


class UnsignedDivide64:
    target = None

    @classmethod
    def setUpClass(cls):
        build = modtest.shared('x70-release')
        manifest = modtest.load_manifest(build)
        payloads = [(int(r['address'], 16), (build/r['file']).read_bytes()) for r in manifest['regions']]
        words = [(int(w['address'], 16), int(w['new'], 16).to_bytes(4, 'little'))
                 for w in manifest['words'] if w['mod'] == 'lib-stock-routines/exr2']
        cls.entry = int(next(w for w in manifest['words'] if w['mod'] == 'lib-stock-routines/exr2')['address'], 16)
        cls.stock = harness(cls.target)
        cls.modded = harness(cls.target, payloads=payloads, patches=words)

    @classmethod
    def tearDownClass(cls):
        cls.stock.board.close()
        cls.modded.board.close()

    def divide(self, harness, numerator, divisor):
        args = (numerator & 0xffffffff, numerator >> 32, divisor & 0xffffffff, divisor >> 32)
        result = harness.call(self.entry, args, max_instructions=20000)
        self.assertTrue(result['returned'], result['failure'])
        return tuple(harness.reg(name) for name in ('r0', 'r1', 'r2', 'r3')), result['instructions']

    def test_every_result_register_matches_stock(self):
        for numerator, divisor in cases():
            with self.subTest(numerator=hex(numerator), divisor=hex(divisor)):
                stock, _ = self.divide(self.stock, numerator, divisor)
                modded, _ = self.divide(self.modded, numerator, divisor)
                self.assertEqual(modded, stock)
                if divisor:
                    quotient, remainder = divmod(numerator, divisor)
                    self.assertEqual(modded, (quotient & 0xffffffff, quotient >> 32,
                                              remainder & 0xffffffff, remainder >> 32))

    def test_32_bit_operands_take_the_hardware_path(self):
        for numerator, divisor in ((0x12345678, 100), (0xffffffff, 51200), (1 << 31, 32768)):
            _, stock = self.divide(self.stock, numerator, divisor)
            _, modded = self.divide(self.modded, numerator, divisor)
            self.assertLessEqual(modded, 16, (hex(numerator), divisor, stock, modded))
            self.assertLess(modded * 5, stock, (hex(numerator), divisor, stock, modded))


for _target in HARNESS:
    _name = 'UnsignedDivide64_' + _target.replace('-', '_')
    globals()[_name] = type(_name, (UnsignedDivide64, unittest.TestCase), dict(target=_target))


if __name__ == '__main__':
    unittest.main()
