"""What EXR II's tasks service says is running, on both emulated cores.

The provider reads each core's scheduler words: the running-task pointer, the
interrupt nesting count and the task table. A stock task, which no mod
started, keeps the kernel's number; a handler is an interrupt; a pointer that
names no table entry is unnamed, never an interrupt. The words are the checked
target's own, so the same cases run for the X70 1.10 and the X-E2S 1.11.

The library builds as Thumb-2 on these bodies and the harness enters ARM code,
so a Thumb function is called through an ARM entry at the end of the region,
the same two words the build gives stock for a Thumb address.
"""
import json
from pathlib import Path
import struct
import unittest

from decomp.mods.lib.tests import modtest
from decomp.tools import mod
from decomp.tools import mod_ninja_probe as probe
from decomp.tools import mod_thumb
from emulator.boards.boot_profile import resolve_boot
from tools.bringup.emulator_target import RECIPES
from tools.emulator.prepare.harness import FirmwareHarness

ROOT = Path(__file__).resolve().parents[6]
TARGETS = ('x70-110', 'xe2s-111')
ENTRY_BYTES = 0x38
INTERRUPT = 0xffffffff
WORDS = ('running_task', 'interrupt_nesting', 'task_table')
CALLS = ('FM_Tasks_current', 'FM_Tasks_providerNative')


def build(target):
    document = json.loads((mod.MODS / 'targets' / f'{target}.json').read_text())
    base, size, _ = mod.target_regions(document)[0]
    generation = probe.build(probe.Request(
        libraries=('tasks',), target=target, mode='runtime', region=(base, size),
        target_symbols=True, keep=CALLS, extern=CALLS),
        root=ROOT / 'out/tests/tasks-exr2-running' / target)
    elf = mod.read_elf((Path(generation) / 'mods.elf').read_bytes())
    symbols = dict(json.loads((Path(generation) / 'manifest.json').read_text())['symbols'])
    symbols.update((name, symbol['value']) for name, symbol in elf['symbols'].items())
    payload, _ = mod.region_image(elf, base, size)
    payload = bytearray(payload.ljust(size, b'\0'))
    thumb = [name for name in CALLS if symbols[name] & 1]
    entries = size - mod_thumb.ENTRY_BYTES * len(thumb)
    assert not any(payload[entries:]), 'the region has no room for the ARM entries'
    for index, name in enumerate(thumb):
        offset = entries + mod_thumb.ENTRY_BYTES * index
        struct.pack_into('<II', payload, offset, mod_thumb.ARM_ENTRY, symbols[name])
        symbols[name] = base + offset
    return base, bytes(payload), symbols


@unittest.skipUnless(modtest.toolchain_available(), 'matching ARM32 compiler is unavailable')
class RunningTask(unittest.TestCase):
    def run_cases(self, target):
        base, payload, symbols = build(target)
        profile = resolve_boot(target, configuration_id=RECIPES[target].configuration_id,
                               overlays=RECIPES[target].overlays)
        sections = tuple(section['name'] for section in profile.manifest['sections']
                         if section['name'] != 'boot')
        h = FirmwareHarness(profile=profile, sections=sections,
                            ram_fixture=(), payloads=((base, payload),))
        out, core_out = h.alloc(12), h.alloc(4)

        def call(name, argument, cpu):
            result = h.call(symbols[name], (argument,), cpu=cpu, max_instructions=10000)
            self.assertIsNone(result['failure'], result)
            self.assertTrue(result['returned'], result)
            return result['registers']['r0']

        for cpu in (0, 1):
            running, nesting, table = (symbols[f'kernel{cpu}_{word}'] for word in WORDS)
            seventh = table + 6 * ENTRY_BYTES
            # running-task word, nesting count -> the kernel's number
            cases = (('stock task', seventh, 0, 7),
                     ('last task', table + 119 * ENTRY_BYTES, 0, 120),
                     ('interrupt handler', seventh, 1, INTERRUPT),
                     ('nested handler', seventh, 2, INTERRUPT),
                     ('no task', 0, 0, 0),
                     ('past the table', table + 120 * ENTRY_BYTES, 0, 0),
                     ('inside an entry', seventh + 4, 0, 0),
                     ('eight bytes into an entry', seventh + 8, 0, 0))
            cases += tuple((f'task {number}', table + (number - 1) * ENTRY_BYTES, 0, number)
                           for number in (1, 2, 33, 64, 99, 119))
            for name, pointer, depth, native in cases:
                with self.subTest(target=target, cpu=cpu, case=name):
                    h.write(running, struct.pack('<I', pointer))
                    h.write(nesting, struct.pack('<I', depth))
                    h.write(out, b'\xaa' * 12)
                    self.assertEqual(call('FM_Tasks_current', out, cpu) & 0xff, 1)
                    # No mod started this task, so the mod task id stays 0.
                    self.assertEqual(struct.unpack('<3I', h.read(out, 12)), (cpu, 0, native))
                    # The trace writers' call still answers zero outside a task.
                    self.assertEqual(call('FM_Tasks_providerNative', core_out, cpu),
                                     0 if native == INTERRUPT else native)
                    self.assertEqual(struct.unpack('<I', h.read(core_out, 4))[0], cpu)
            h.write(nesting, bytes(4))

    def test_x70_110(self):
        self.run_cases('x70-110')

    def test_xe2s_111(self):
        self.run_cases('xe2s-111')


if __name__ == '__main__':
    unittest.main()
