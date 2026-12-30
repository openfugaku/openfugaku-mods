"""hardware-divide on the X-T20 2.11: the A7 thunk agrees with stock.

The X-Processor Pro provider's divide.S (lib/stock-routines/xpp) is assembled
for Cortex-A7 by the pinned Arm GNU toolchain and linked into a small
freestanding payload at the target's card mod region (no shared mod-image
build). The test runs that thunk directly beside the stock kernel routine in
the isolated Cortex-A7 harness: stock and modded return identical r0-r3 for
676 inputs plus the 64-bit constant-divisor cases. Calling the thunk directly equals an installed hook, whose
`ldr pc` long branch enters it from the stock entry; the thunk replays both
replaced compares and its fallback continues in the stock kernel routine at
+8.
"""
from pathlib import Path
import json
import random
import unittest

from elftools.elf.elffile import ELFFile

from decomp.tools.mod_ninja_compile import ObjectEdge, register_object
from decomp.tools.mod_ninja_link import LinkEdge, register_link
from decomp.tools.ninja_graph import NinjaWorkspace, write_if_changed
from toolchains import arm_gnu
from tools.emulator.prepare.harness import FirmwareHarness

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]
XT20 = 'xt20-211'
TARGET = json.loads((ROOT / 'decomp/mods/targets' / f'{XT20}.json').read_text())
ENTRY = int(TARGET['symbols']['stock_aeabi_uldivmod'], 16)
# The card's executable mod region, beyond ARM branch range of ENTRY: the
# reason for the long-branch hook.
BASE = int(TARGET['card_regions'][0]['address'], 16)
MASK64 = (1 << 64) - 1


def xt20_profile():
    from emulator.boards.profile import freeze
    from tools import firmware_registry as registry
    from tools.emulator.prepare.firmware_profile import ResolvedProfile
    from tools.emulator.prepare.reference_profiles import resolve_soc
    entry = registry.load(XT20)
    board = dict(dram_address_space=dict(limit_bytes=0x8000000,
        basis='128 MiB isolated caller allocation; no physical capacity claim.'))
    return ResolvedProfile(firmware_id=XT20, profile_file=None, soc=freeze(resolve_soc('xpp')),
        board=freeze(board), firmware=freeze({}), _manifest=freeze(registry.mapped_manifest(entry)),
        flash_storage=b'', root=registry.ROOT)


def xt20_harness(**options):
    profile = xt20_profile()
    return FirmwareHarness(profile=profile, stock_units=('kernel',),
        sections=[section['name'] for section in profile.manifest['sections']] + ['kernel'],
        ram_fixture=(), fetch_guard=True, **options)


def a7_thunk():
    """Assemble the mod's own divide.S for the X-T20 and return its image and entry."""
    compiler = arm_gnu.bin_directory(ROOT)
    if compiler is None:
        raise unittest.SkipTest('pinned Arm GNU 13.2.Rel1 toolchain is unavailable')
    pins = arm_gnu.pins_file(ROOT)
    tools = arm_gnu.verified_files(compiler, json.loads(pins.read_text()))
    tool_files = [compiler.parent / name for name in tools]
    include = ROOT / 'decomp/mods/include'
    workspace = NinjaWorkspace(MOD / 'out/tests/xt20-equivalence')
    workspace.directory.mkdir(parents=True, exist_ok=True)
    source = ROOT / 'decomp/mods/lib/stock-routines/xpp/divide.S'
    script = workspace.directory / 'thunk.ld'
    elf = workspace.directory / 'thunk.elf'
    with workspace.locked() as run:
        write_if_changed(
            script,
            f'SECTIONS {{ . = {BASE:#x}; .text : {{ *(.text .text.*) }} '
            '/DISCARD/ : { *(.x70mod.*) *(.comment) *(.note*) *(.ARM.exidx* .ARM.extab*) } }\n')
        obj = register_object(run, ObjectEdge(
            compiler / 'arm-none-eabi-gcc', source,
            ('-mcpu=cortex-a7', '-marm', f'-I{include}'),
            inputs=(pins, *tool_files),
        ), directory=workspace.directory)
        register_link(run, LinkEdge(
            compiler / 'arm-none-eabi-ld', script, (obj,),
            symbols={'stock_aeabi_uldivmod': ENTRY}, flags=(),
        ), elf=elf, map_file=workspace.directory / 'thunk.map')
        run.build(elf)
    with elf.open('rb') as stream:
        image = ELFFile(stream)
        code = image.get_section_by_name('.text')
        symbols = {symbol.name: symbol['st_value']
                   for symbol in image.get_section_by_name('.symtab').iter_symbols()}
        return code['sh_addr'], code.data(), symbols['FM_hardwareDivide64']


def cases():
    edges = [0, 1, 2, 3, 7, 10, 100, 0xffff, 0x10000, 0x7fffffff, 0x80000000, 0xfffffffe, 0xffffffff]
    pairs = [(n, d) for n in edges for d in edges]
    pairs += [(0, 0), (5, 0), (1 << 32, 0), (1 << 40, 3), (MASK64, 1), (MASK64, 1 << 32), (12345, 1 << 33)]
    rng = random.Random(20261125)
    pairs += [(rng.getrandbits(32), rng.getrandbits(rng.choice((1, 8, 16, 24, 32))) or 1) for _ in range(400)]
    pairs += [(rng.getrandbits(64), rng.getrandbits(rng.choice((16, 32, 48, 64)))) for _ in range(100)]
    # The X-T20 constant paths: 64-bit numerators over 2^k, 100 and 3100, at
    # power-of-two edges and around exact multiples.
    for divisor in (1, 2, 4, 1 << 20, 1 << 31, 100, 3100):
        pairs += [(((1 << k) + edge) & MASK64, divisor) for k in range(32, 64, 7) for edge in (-1, 0, 1)]
        for quotient in (rng.getrandbits(64) // divisor for _ in range(20)):
            pairs += [(quotient * divisor + rest, divisor) for rest in (0, divisor - 1)]
    return pairs


class UnsignedDivide64Xt20(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        base, image, cls.modded_entry = a7_thunk()
        cls.stock = xt20_harness()
        cls.modded = xt20_harness(payloads=((base, image),))

    @classmethod
    def tearDownClass(cls):
        for harness in (cls.stock, cls.modded):
            board = getattr(harness, 'board', None)
            if board is not None:
                board.close()

    @staticmethod
    def code_ranges(harness):
        # The kernel unit holding the entry (its callees are in the same unit)
        # and the mod payload.
        base, body = next((base, body) for base, body in harness.images
                          if base <= ENTRY < base + len(body))
        return ([(base, base + len(body))]
                + [(base, base + len(body)) for base, body in harness.payloads])

    def divide(self, harness, entry, numerator, divisor):
        args = (numerator & 0xffffffff, numerator >> 32, divisor & 0xffffffff, divisor >> 32)
        result = harness.call(entry, args, max_instructions=20000,
                              allowed_code=self.code_ranges(harness))
        self.assertTrue(result['returned'], result['failure'])
        if result.get('registers') is not None:
            return tuple(result['registers'][name] for name in ('r0', 'r1', 'r2', 'r3')), result['instructions']
        return tuple(harness.reg(name) for name in ('r0', 'r1', 'r2', 'r3')), result['instructions']

    def test_region_is_beyond_branch_range(self):
        self.assertGreater(abs(BASE - ENTRY), 32 << 20)

    def test_every_result_register_matches_stock(self):
        for numerator, divisor in cases():
            with self.subTest(numerator=hex(numerator), divisor=hex(divisor)):
                stock, _ = self.divide(self.stock, ENTRY, numerator, divisor)
                modded, _ = self.divide(self.modded, self.modded_entry, numerator, divisor)
                self.assertEqual(modded, stock)
                if divisor:
                    quotient, remainder = divmod(numerator, divisor)
                    self.assertEqual(modded, (quotient & 0xffffffff, quotient >> 32,
                                              remainder & 0xffffffff, remainder >> 32))

    def test_32_bit_operands_take_the_hardware_path(self):
        for numerator, divisor in ((0x12345678, 100), (0xffffffff, 51200), (1 << 31, 32768),
                                   (1_000_000_000, 1_000_000)):
            with self.subTest(numerator=hex(numerator), divisor=divisor):
                _, stock = self.divide(self.stock, ENTRY, numerator, divisor)
                _, modded = self.divide(self.modded, self.modded_entry, numerator, divisor)
                self.assertLessEqual(modded, 10, (hex(numerator), divisor, stock, modded))
                self.assertLess(modded * 5, stock, (hex(numerator), divisor, stock, modded))

    def test_64_bit_numerators_over_the_calc1_divisors_are_fast(self):
        for divisor, limit in ((2, 20), (4, 20), (100, 48), (3100, 52)):
            with self.subTest(divisor=divisor):
                numerator = 0x0123456789abcdef
                _, stock = self.divide(self.stock, ENTRY, numerator, divisor)
                _, modded = self.divide(self.modded, self.modded_entry, numerator, divisor)
                self.assertLessEqual(modded, limit, (divisor, stock, modded))
                self.assertLess(modded * 5, stock, (divisor, stock, modded))

    def test_zero_divisor_and_true_64_bit_inputs_stay_on_stock(self):
        for numerator, divisor in ((12345, 0), (0, 0), (1 << 63, 5), (MASK64, 1 << 32), (1 << 40, 3)):
            with self.subTest(numerator=hex(numerator), divisor=hex(divisor)):
                stock_result, stock = self.divide(self.stock, ENTRY, numerator, divisor)
                modded_result, modded = self.divide(self.modded, self.modded_entry, numerator, divisor)
                self.assertEqual(modded_result, stock_result)
                # The thunk's own tests, the two replayed compares and the ldr pc.
                self.assertLessEqual(modded - stock, 16, (hex(numerator), divisor, stock, modded))


if __name__ == '__main__':
    unittest.main()
