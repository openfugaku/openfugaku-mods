"""The X-Processor Pro level hooks beside X-T20 2.11's stock level code.

The provider (lib/electronic-level/xpp/level.S) and the pure filter are built for Cortex-A7 and
linked at the target's card mod region, without a shared mod-image build. The hook records are
read back from the linked file and written into the stock code, so each case enters stock at the
hooked block and stops where stock continues, once with the hooks and once without.
"""
from decimal import ROUND_HALF_UP, Decimal
from pathlib import Path
import json
import random
import struct
import unittest

from elftools.elf.elffile import ELFFile

from decomp.tools.mod_ninja_compile import ObjectEdge, register_object
from decomp.tools.mod_ninja_link import LinkEdge, register_link
from decomp.tools.ninja_graph import NinjaWorkspace, write_if_changed
from toolchains import arm_gnu
from tools import firmware_registry as registry
from tools.emulator.prepare.harness import FirmwareHarness

LIB = Path(__file__).resolve().parents[1]
MODS = LIB.parents[1]
ROOT = MODS.parents[1]
XT20 = 'xt20-211'
TARGET = json.loads((MODS / 'targets' / f'{XT20}.json').read_text())
SYMBOLS = {name: int(address, 16) for name, address in TARGET['symbols'].items() if name.startswith('level_')}
BASE = int(TARGET['card_regions'][0]['address'], 16)
SECTION = 'stream-0023025c'
KIND_WORD, KIND_LONG_BRANCH = 3, 12  # fm_hook.h, X70MOD_KIND_*
LONG_BRANCH = 0xe51ff004  # ldr pc, [pc, #-4]
STATE = 0xfdad50
SCRATCH = 0xfdaee8
STATE_SIZE = 0x400
# A stack frame for the middle of the task: stock keeps r11 0xa4 above sp.
SP = 0x7efe000
FP = SP + 0xa4
# Stock loads these before the magnitude check: d11 = 1000.0 and d10 = 100.0.
STOCK_CONSTANTS = 0xc795d0

# Enters the stock magnitude block with the constants the start of the task leaves in d10 and d11.
ENTER_MAGNITUDE = '''
    .syntax unified
    .arm
    .fpu neon-vfpv4
    .text
    .global enter_magnitude
enter_magnitude:
    ldr ip, =%#x
    vldr d11, [ip]
    vldr d10, [ip, #8]
    ldr pc, =level_magnitude_site
    .ltorg
''' % STOCK_CONSTANTS


def build():
    """The linked provider: its code bytes, symbols and hook records."""
    compiler = arm_gnu.bin_directory(ROOT)
    if compiler is None:
        raise unittest.SkipTest('pinned Arm GNU 13.2.Rel1 toolchain is unavailable')
    pins = arm_gnu.pins_file(ROOT)
    tools = arm_gnu.verified_files(compiler, json.loads(pins.read_text()))
    tool_files = [compiler.parent / name for name in tools]
    workspace = NinjaWorkspace(LIB / 'out/tests/xt20')
    workspace.directory.mkdir(parents=True, exist_ok=True)
    script = workspace.directory / 'level.ld'
    enter = workspace.directory / 'enter.S'
    elf = workspace.directory / 'level.elf'
    filter_lib = MODS / 'lib/level-filter'
    flags = ('-mcpu=cortex-a7', '-marm', '-ffreestanding', '-std=gnu99', '-Os',
             f'-I{MODS / "include"}', f'-I{filter_lib / "include"}')
    with workspace.locked() as run:
        write_if_changed(enter, ENTER_MAGNITUDE)
        write_if_changed(script, f'SECTIONS {{ . = {BASE:#x}; .text : {{ *(.text .text.* .rodata .rodata.*) }} '
                         '.hooks : { KEEP(*(.x70mod.hooks)) } .strings : { *(.x70mod.strings) } '
                         '/DISCARD/ : { *(.x70mod.*) *(.comment) *(.note*) *(.ARM.exidx* .ARM.extab*) } }\n')
        objects = tuple(register_object(run, ObjectEdge(compiler / 'arm-none-eabi-gcc', source, flags,
                                                        inputs=(pins, *tool_files)), directory=workspace.directory)
                        for source in (LIB / 'xpp/level.S', filter_lib / 'filter.c', enter))
        register_link(run, LinkEdge(compiler / 'arm-none-eabi-ld', script, objects, symbols=SYMBOLS, flags=()),
                      elf=elf, map_file=workspace.directory / 'level.map')
        run.build(elf)
    with elf.open('rb') as stream:
        image = ELFFile(stream)
        code = image.get_section_by_name('.text').data()
        symbols = {s.name: s['st_value'] for s in image.get_section_by_name('.symtab').iter_symbols()}
        hooks = list(struct.iter_unpack('<5I', image.get_section_by_name('.hooks').data()))
    return code, symbols, hooks


def xt20_profile():
    from emulator.boards.profile import freeze
    from tools.emulator.prepare.firmware_profile import ResolvedProfile
    from tools.emulator.prepare.reference_profiles import resolve_soc
    board = dict(dram_address_space=dict(limit_bytes=0x8000000,
        basis='128 MiB isolated caller allocation; no physical capacity claim.'))
    return ResolvedProfile(firmware_id=XT20, profile_file=None, soc=freeze(resolve_soc('xpp')),
        board=freeze(board), firmware=freeze({}), _manifest=freeze(registry.mapped_manifest(registry.load(XT20))),
        flash_storage=b'', root=registry.ROOT)


def harness(code, patches=()):
    return FirmwareHarness(profile=xt20_profile(), stock_units=('kernel',), sections=(SECTION, 'kernel'),
                           payloads=((BASE, code),), patches=patches,
                           ram_fixture=((STATE, bytes(STATE_SIZE)),), fetch_guard=True)


def signed64(low, high):
    return struct.unpack('<q', struct.pack('<II', low, high))[0]


class LevelXt20(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.harnesses = []
        cls.code, cls.symbols, cls.hooks = build()
        cls.patches = tuple((address, struct.pack('<I', LONG_BRANCH if kind == KIND_LONG_BRANCH else value))
                            for kind, address, value, _, _ in cls.hooks)
        cls.stock = harness(cls.code)
        cls.modded = harness(cls.code, cls.patches)
        cls.harnesses = [cls.stock, cls.modded]
        # The level's divides end in the kernel's __aeabi_uldivmod.
        cls.executable = [(base, base + len(body)) for base, body in cls.stock.images + cls.stock.payloads]
        for each in cls.harnesses:
            for stop in ('level_median_site', 'level_magnitude_site'):
                each.stop_at(SYMBOLS[stop] + {'level_median_site': 0xb8, 'level_magnitude_site': 0x14c}[stop])
            each.stop_at(SYMBOLS['level_set_status'])

    def run_at(self, each, entry, registers=None, **options):
        # Stock tasks run with VFP on, and the level's angle and size arithmetic uses it.
        result = each.call(entry, max_instructions=20000, coprocessor_guard=False,
                           registers=dict(registers or {}, cpacr=0xf << 20, fpexc=1 << 30),
                           allowed_code=self.executable, **options)
        self.assertIsNone(result['failure'])
        return result

    def test_every_hook_replaces_the_stock_words_it_names(self):
        self.assertEqual(len(self.hooks), 11)
        self.assertEqual({kind for kind, *_ in self.hooks}, {KIND_WORD, KIND_LONG_BRANCH})
        for _, address, _, expected, _ in self.hooks:
            with self.subTest(address=hex(address)):
                self.assertEqual(struct.unpack('<I', self.stock.read(address, 4))[0], expected)

    def test_medians_match_stock_for_three_samples(self):
        rng = random.Random(20261227)
        rows = [[-1, 0, 1] * 3, [5] * 9, [32767, -32768, 0] * 3, [3, 2, 1, 1, 3, 2, 2, 1, 3]]
        rows += [[rng.randint(-32768, 32767) for _ in range(9)] for _ in range(60)]
        for row in rows:
            seen = []
            for each in self.harnesses:
                for offset, axis in zip((0x46, 0x5a, 0x6e), (row[:3], row[3:6], row[6:])):
                    each.write(STATE + offset, struct.pack('<3h', *axis))
                result = self.run_at(each, SYMBOLS['level_median_site'], stack_pointer=SP,
                                     registers=dict(r4=STATE, r5=SCRATCH, r6=3, r9=6, r11=FP))
                self.assertEqual(result['stopped_at']['address'], SYMBOLS['level_median_site'] + 0xb8)
                registers = result['registers']
                self.assertEqual((registers['r4'], registers['r6'], registers['r11'], registers['sp']),
                                 (STATE, 3, FP, SP))
                # Stock multiplies these and keeps the low half of the sums.
                seen.append([registers[name] & 0xffff for name in ('r1', 'r2', 'r3')])
            self.assertEqual(seen[1], seen[0], row)
            self.assertEqual(seen[0], [sorted(row[i:i + 3])[1] & 0xffff for i in (0, 3, 6)])

    def test_angles_match_stock_over_and_past_the_table(self):
        for name in ('level_angle_microradians', 'level_angle_centidegrees'):
            for value in (*range(0, 930, 11), *range(930, 950), 1 << 20, 1 << 31, (1 << 32) + 5, 1 << 40):
                with self.subTest(function=name, value=value):
                    seen = [self.run_at(each, SYMBOLS[name], args=(value & 0xffffffff, value >> 32))
                            for each in self.harnesses]
                    self.assertTrue(all(result['returned'] for result in seen))
                    stock, modded = (signed64(r['registers']['r0'], r['registers']['r1']) for r in seen)
                    self.assertEqual(modded, stock)
                    self.assertEqual(seen[1]['registers']['r4'], seen[0]['registers']['r4'])
                    self.assertLess(seen[1]['instructions'], seen[0]['instructions'])

    def test_the_magnitude_check_takes_stocks_branch(self):
        rng = random.Random(1227)
        for low, high in ((80, 120), (90, 110), (0, 255)):
            for each in self.harnesses:
                each.write(STATE + 0xec, bytes((high, low)))
            axes = [(0, 0, 0), (1000, 0, 0), (-1000, 0, 0), (577, -577, 577)]
            for bound in (low * 10, high * 10):
                axes += [(bound + step, minor, 0) for step in (-1, 0, 1) for minor in (0, 20, 31, 32, 33, 45)
                         if bound + step >= 0]
            axes += [tuple(rng.randint(-1500, 1500) for _ in range(3)) for _ in range(60)]
            for x, y, z in axes:
                with self.subTest(limits=(low, high), axes=(x, y, z)):
                    seen = [self.run_at(each, self.symbols['enter_magnitude'], registers=dict(
                        r3=STATE, r4=x, r6=y, r8=z, r11=FP), stack_pointer=SP)
                        for each in self.harnesses]
                    stock, modded = (r['stopped_at']['address'] for r in seen)
                    self.assertEqual(modded, stock)
                    size = int(Decimal(x * x + y * y + z * z).sqrt().to_integral_value(ROUND_HALF_UP))
                    passed = low * 10 <= size <= high * 10
                    self.assertEqual(stock, SYMBOLS['level_magnitude_site'] + 0x14c if passed
                                     else SYMBOLS['level_set_status'])
                    if not passed:
                        self.assertEqual([r['registers']['r2'] for r in seen], [4, 4])


if __name__ == '__main__':
    unittest.main()
