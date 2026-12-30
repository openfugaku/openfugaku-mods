"""live-view-speedups: stock and modded routines return identical results, in fewer instructions."""
from pathlib import Path
import random
import struct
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


def logarithm_inputs():
    values = [0, 1, 2, 3, 255, 256, 257, 511, 512, 0x7fffffff, 0x80000000, 0xffffffff]
    values += [1 << bit for bit in range(32)] + [(1 << bit) - 1 for bit in range(2, 33)]
    rng = random.Random(20261109)
    values += [rng.getrandbits(rng.randint(1, 32)) for _ in range(400)]
    return values


def sort_inputs():
    rng = random.Random(20261109)
    arrays = [list(range(256)), list(range(255, -1, -1)), [7] * 256, [-32768, 32767] * 128]
    arrays += [[rng.randint(-32768, 32767) for _ in range(256)] for _ in range(8)]
    arrays += [[rng.randint(-4, 4) for _ in range(256)] for _ in range(4)]
    arrays += [[rng.randint(-1000, 1000) for _ in range(count)] for count in (1, 2, 3, 17, 131, 133)]
    return arrays


class LiveViewSpeedups:
    target = None

    @classmethod
    def setUpClass(cls):
        build = modtest.shared('x70-release')
        manifest = modtest.load_manifest(build)
        payloads = [(int(r['address'], 16), (build/r['file']).read_bytes()) for r in manifest['regions']]
        words = [w for w in manifest['words'] if w['mod'] == 'lib-stock-routines/exr2/live-view']
        patches = [(int(w['address'], 16), int(w['new'], 16).to_bytes(4, 'little')) for w in words]
        cls.logarithm = int(next(w for w in words if w['kind'] == 'insn')['address'], 16) - 0x1c
        cls.sort = int(next(w for w in words if w['kind'] == 'override-entry')['address'], 16)
        cls.template = int(next(w for w in words if w['kind'] == 'bl')['address'], 16) - 0x14
        cls.stock = harness(cls.target)
        cls.modded = harness(cls.target, payloads=payloads, patches=patches)
        cls.buffers = {h: h.alloc(512) for h in (cls.stock, cls.modded)}

    @classmethod
    def tearDownClass(cls):
        cls.stock.board.close()
        cls.modded.board.close()

    def call(self, harness, entry, args):
        result = harness.call(entry, args, max_instructions=2_000_000)
        self.assertTrue(result['returned'], result['failure'])
        return result['instructions']

    def logarithm_of(self, harness, value):
        buffer = self.buffers[harness]
        harness.write(buffer, b'\xa5\xa5')
        instructions = self.call(harness, self.logarithm, (value, buffer))
        return (harness.reg('r0'), harness.read(buffer, 2)), instructions

    def sorted_by(self, harness, values):
        buffer = self.buffers[harness]
        harness.write(buffer, struct.pack(f'<{len(values)}h', *values))
        instructions = self.call(harness, self.sort, (buffer, len(values)))
        return list(struct.unpack(f'<{len(values)}h', harness.read(buffer, 2 * len(values)))), instructions

    def test_logarithm_matches_stock(self):
        stock_total = modded_total = 0
        for value in logarithm_inputs():
            with self.subTest(value=hex(value)):
                stock, stock_count = self.logarithm_of(self.stock, value)
                modded, modded_count = self.logarithm_of(self.modded, value)
                self.assertEqual(modded, stock)
                stock_total += stock_count
                modded_total += modded_count
        self.assertLess(modded_total * 2, stock_total, (stock_total, modded_total))

    def test_sort_matches_stock(self):
        for values in sort_inputs():
            with self.subTest(count=len(values), head=values[:4]):
                stock, stock_count = self.sorted_by(self.stock, values)
                modded, modded_count = self.sorted_by(self.modded, values)
                self.assertEqual(modded, stock)
                self.assertEqual(modded, sorted(values))
                if len(values) == 256:
                    self.assertLess(modded_count * 5, stock_count, (stock_count, modded_count))

    def test_template_copy_matches_stock(self):
        copies = []
        for harness in (self.stock, self.modded):
            buffer = self.buffers[harness]
            harness.write(buffer, b'\xa5' * 8)
            instructions = self.call(harness, self.template, (buffer + 1,))
            copies.append((harness.reg('r0') - buffer, harness.read(buffer, 8), instructions))
        (stock_r0, stock_bytes, stock_count), (modded_r0, modded_bytes, modded_count) = copies
        self.assertEqual((modded_r0, modded_bytes), (stock_r0, stock_bytes))
        self.assertLess(modded_count * 2, stock_count, (stock_count, modded_count))


for _target in HARNESS:
    _name = 'LiveViewSpeedups_' + _target.replace('-', '_')
    globals()[_name] = type(_name, (LiveViewSpeedups, unittest.TestCase), dict(target=_target))


if __name__ == '__main__':
    unittest.main()
