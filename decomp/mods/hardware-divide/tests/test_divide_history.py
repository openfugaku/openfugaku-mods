"""The history-divide thunk agrees with stock's kernel divide on the X-E2 4.11.

lib/stock-routines/exr2/history-divide/divide.S is assembled and linked alone
at the body's own mod region (no shared mod-image build) and its thunk runs
beside the stock __aeabi_uidiv it calls for a zero divisor. The hook sites are
checked against the mapped stock image.
"""

import json
from pathlib import Path
import random
import struct
import unittest

from elftools.elf.elffile import ELFFile

from decomp.tools.mod_ninja_compile import ObjectEdge, register_object
from decomp.tools.mod_ninja_link import LinkEdge, register_link
from decomp.tools.ninja_graph import NinjaWorkspace, write_if_changed
from emulator.boards.boot_profile import resolve_boot
from toolchains import arm_gnu
from tools.emulator.prepare.harness import FirmwareHarness

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]
MODS = ROOT / 'decomp/mods'
SOURCE = MODS / 'lib/stock-routines/exr2/history-divide/divide.S'
TARGET = json.loads((MODS / 'targets/xe2-411.json').read_text())
BASE = int(TARGET['regions'][0]['address'], 16)
STOCK_DIVIDE = 0x0004DA40
HOOK_SITES = (0x012C5D5C, 0x012C5D6C, 0x012C5D7C)


def branch_target(address, word):
    displacement = ((word & 0xFFFFFF) ^ 0x800000) - 0x800000
    return address + 8 + displacement * 4


def thunk():
    compiler = arm_gnu.bin_directory(ROOT)
    if compiler is None:
        raise unittest.SkipTest('pinned Arm GNU 13.2.Rel1 toolchain is unavailable')
    pins = arm_gnu.pins_file(ROOT)
    tools = arm_gnu.verified_files(compiler, json.loads(pins.read_text()))
    workspace = NinjaWorkspace(MOD / 'out/tests/xe2-history-divide')
    workspace.directory.mkdir(parents=True, exist_ok=True)
    script, elf = workspace.directory / 'thunk.ld', workspace.directory / 'thunk.elf'
    with workspace.locked() as run:
        write_if_changed(
            script,
            f'SECTIONS {{ . = {BASE:#x}; .text : {{ *(.text .text.*) }} '
            '/DISCARD/ : { *(.x70mod.*) *(.comment) *(.note*) *(.ARM.exidx* .ARM.extab*) } }\n')
        obj = register_object(run, ObjectEdge(
            compiler / 'arm-none-eabi-gcc', SOURCE, ('-mcpu=cortex-r4', '-marm', f"-I{MODS / 'include'}"),
            inputs=(pins, *(compiler.parent / name for name in tools))), directory=workspace.directory)
        register_link(run, LinkEdge(
            compiler / 'arm-none-eabi-ld', script, (obj,),
            symbols={'stock_aeabi_uidiv': STOCK_DIVIDE}, flags=()), elf=elf, map_file=workspace.directory / 'thunk.map')
        run.build(elf)
    with elf.open('rb') as stream:
        image = ELFFile(stream)
        symbols = {row.name: row['st_value'] for row in image.get_section_by_name('.symtab').iter_symbols()}
        return image.get_section_by_name('.text').data(), symbols['FM_hardwareDivide32']


class Xe2HistoryDivide(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        code, cls.thunk = thunk()
        cls.harness = FirmwareHarness(
            profile=resolve_boot('xe2-411', overlays=()),
            sections=('stream-0016025c', 'stream-0032025c', 'kernel0'),
            stock_units=('kernel0',),
            ram_fixture=(),
            payloads=((BASE, code),),
        )
        cls.addClassCleanup(cls.harness.board.close)

    def divide(self, entry, numerator, divisor):
        result = self.harness.call(entry, (numerator, divisor), max_instructions=20000)
        self.assertTrue(result['returned'], result['failure'])
        return self.harness.reg('r0'), result['instructions']

    def test_hooks_name_stock_calls_of_the_divide(self):
        source = SOURCE.read_text()
        for call in (9, 10, 11):
            self.assertIn('fm_hook_call adjustment_capture_weighted_history, stock_aeabi_uidiv, '
                          f'{call}, FM_hardwareDivide32', source)
        for site in HOOK_SITES:
            word, = struct.unpack('<I', self.harness.read(site, 4))
            self.assertEqual((word >> 24, branch_target(site, word)), (0xEB, STOCK_DIVIDE), hex(site))

    def test_wiring_selects_the_part_where_the_function_is_located(self):
        for body, selected in (('xe2-411', True), ('xe2s-111', True), ('xt10-131', True), ('x100t-111', True),
                               ('x70-110', False)):
            wiring = json.loads((MODS / f'targets/wiring/{body}.json').read_text())
            self.assertEqual('stock-routines/exr2/history-divide' in wiring['libs']['stock-routines'], selected, body)

    def test_quotients_match_stock(self):
        edges = [0, 1, 2, 3, 9, 10, 11, 100, 255, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF]
        rng = random.Random(20261109)
        cases = [(n, d) for n in edges for d in edges if d]
        cases.extend((rng.getrandbits(32), rng.randint(1, 255)) for _ in range(300))
        stock_total = modded_total = 0
        for numerator, divisor in cases:
            with self.subTest(numerator=hex(numerator), divisor=divisor):
                stock, stock_count = self.divide(STOCK_DIVIDE, numerator, divisor)
                modded, modded_count = self.divide(self.thunk, numerator, divisor)
                self.assertEqual(modded, stock)
                self.assertEqual(modded, numerator // divisor)
                stock_total += stock_count
                modded_total += modded_count
        self.assertLess(modded_total * 3, stock_total)

    def test_zero_divisors_reach_the_original_error_handler(self):
        branch = STOCK_DIVIDE + 0xF0
        word = int.from_bytes(self.harness.read(branch, 4), 'little')
        self.assertEqual(word >> 24, 0xEA)
        handler = branch_target(branch, word)
        self.assertEqual(handler, 0x00043734)
        self.harness.stop_at(handler, label='Stock divide-by-zero reporting boundary')
        self.addCleanup(self.harness.remove, handler)
        for numerator in (0, 1, 255, 0x80000000, 0xFFFFFFFF):
            observed = []
            for entry in (STOCK_DIVIDE, self.thunk):
                result = self.harness.call(entry, (numerator, 0), max_instructions=20000)
                self.assertFalse(result['returned'], result)
                self.assertEqual(result['stopped_at'], handler, result)
                self.assertIsNone(result['failure'], result)
                observed.append(tuple(self.harness.reg(name) for name in ('r0', 'r1', 'lr')))
            self.assertEqual(observed[0], observed[1], numerator)
