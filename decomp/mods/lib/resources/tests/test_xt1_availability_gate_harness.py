"""Run the XT1 availability gate and its native fallback on real stock bytes."""
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[5]
RESOURCES = Path(__file__).resolve().parents[1]
SETTINGS = RESOURCES / 'settings'

from decomp.tools import build
from decomp.tools import mod
from decomp.tools import mod_port
from emulator.boards.boot_profile import resolve_boot
from tools.emulator.prepare.harness import FirmwareHarness
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs


XT1_ENTRY = 0x0107b890
XT1_ENTRY_WORD = 0xe92d4ff0
X70_ENTRY_WORD = 0xe92d4df0
PAYLOAD_BASE = 0x004d0000

GATE_ASM = r"""
#include "x70mod.h"
#include "x70_mod_setting_ids.h"
.syntax unified
.arm
#include <target/fm_settings_availability.h>
"""

FIXTURE_ASM = r"""
.syntax unified
.arm

.section .text.xt1_availability_test_stubs,"ax",%progbits
.balign 4
.global x70_mod_setting_gate_owns
.type x70_mod_setting_gate_owns,%function
x70_mod_setting_gate_owns:
    ldr r2, =xt1_availability_registry_probe
    str r0, [r2, #0]
    str r1, [r2, #4]
    cmp r0, #0x7000
    cmpne r0, #0x7100
    moveq r0, #1
    movne r0, #0
    bx lr
.size x70_mod_setting_gate_owns,.-x70_mod_setting_gate_owns

.global x70_mod_setting_availability
.type x70_mod_setting_availability,%function
x70_mod_setting_availability:
    ldr r2, =xt1_availability_mod_probe
    str r0, [r2, #0]
    str r1, [r2, #4]
    mov r0, #0x45
    bx lr
.size x70_mod_setting_availability,.-x70_mod_setting_availability

.section .data.xt1_availability_test,"aw",%progbits
.balign 4
.global xt1_availability_registry_probe
xt1_availability_registry_probe:
    .space 8
.global xt1_availability_mod_probe
xt1_availability_mod_probe:
    .space 8
"""

LINKER_SCRIPT = f"""
OUTPUT_FORMAT(elf32-littlearm)
OUTPUT_ARCH(arm)
ENTRY(x70_settings_availability_gate)
SECTIONS
{{
    . = {PAYLOAD_BASE:#x};
    .text.gate : {{ KEEP(*(.text.x70_settings_availability_gate)) }}
    . = ALIGN(4);
    .text.xt1_availability_test_stubs : {{ KEEP(*(.text.xt1_availability_test_stubs)) }}
    . = ALIGN(4);
    .data.xt1_availability_test : {{ KEEP(*(.data.xt1_availability_test)) }}
    /DISCARD/ : {{ *(.x70mod*) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) *(.comment) }}
}}
"""


class Xt1AvailabilityGateHarnessTests(unittest.TestCase):
    def target(self, firmware_id):
        return json.loads(
            (ROOT / 'decomp/mods/targets' / f'{firmware_id}.json').read_text()
        )

    def availability_providers(self, firmware_id):
        """Selected settings libraries that provide the availability header."""
        libraries = mod.resolve_libs(
            [{'name': 'availability-gate-test', 'libs': ['resources/settings']}],
            target=self.target(firmware_id), compiler_runtime=None,
        )
        return [library for library in libraries
                if (Path(library['directory']) / 'include/target/fm_settings_availability.h').is_file()]

    def build_payload(self, directory):
        provider, = self.availability_providers('xt1-552')
        directory = Path(directory)
        gate = directory / 'availability_gate.S'
        gate.write_text(GATE_ASM)
        fixture = directory / 'xt1_availability_test_stubs.S'
        fixture.write_text(FIXTURE_ASM)
        script = directory / 'xt1_availability_test.ld'
        script.write_text(LINKER_SCRIPT)
        objects = []
        for source_path, name in ((gate, 'availability_gate.o'), (fixture, 'test_stubs.o')):
            output = directory / name
            command = [
                build.CC, '-c', '-x', 'assembler-with-cpp', '-marm',
                '-mcpu=cortex-r4', '-I', str(ROOT / 'decomp/mods/include'),
                '-I', str(Path(provider['directory']) / 'include'),
                '-I', str(RESOURCES / 'include'), str(source_path), '-o', str(output),
            ]
            compiled = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
            objects.append(output)

        linked = directory / 'xt1_availability_test.elf'
        link_result = subprocess.run(
            [build.LD, '-T', str(script), '-o', str(linked), str(objects[0]),
             str(objects[1]), f'--defsym=ui_setting_availability={XT1_ENTRY:#x}'],
            capture_output=True, text=True,
        )
        self.assertEqual(link_result.returncode, 0,
                         link_result.stdout + link_result.stderr)

        image = directory / 'xt1_availability_test.bin'
        copied = subprocess.run([build.OBJCOPY, '-O', 'binary', str(linked), str(image)],
                                capture_output=True, text=True)
        self.assertEqual(copied.returncode, 0, copied.stdout + copied.stderr)
        with linked.open('rb') as stream:
            symbols = {
                symbol.name: int(symbol['st_value'])
                for symbol in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()
            }
        return image.read_bytes(), symbols, objects[0]

    def test_targets_select_one_availability_provider_each(self):
        self.assertEqual([library['library'] for library in self.availability_providers('x70-110')],
                         ['resources/settings-availability-x70'])
        self.assertEqual([library['library'] for library in self.availability_providers('xt1-552')],
                         ['resources/settings-gates-xt1'])

    def test_hook_names_both_entry_words(self):
        with tempfile.TemporaryDirectory() as directory:
            _, _, gate_object = self.build_payload(directory)
            _, hooks = mod_port.object_inputs(gate_object)
        hook, = hooks
        self.assertEqual((hook['kind'], hook['site'], hook['expected'], hook['target_word']),
                         (5, ('ui_setting_availability', 0), X70_ENTRY_WORD, XT1_ENTRY_WORD))
        source = StockInputs('x70-110')
        target = StockInputs('xt1-552')
        verified = mod_port.verify_hook(hook, target.rows, source.read, target.read)
        self.assertEqual((verified['address'], verified['stock_word']), (XT1_ENTRY, XT1_ENTRY_WORD))

    def test_xt1_registered_unregistered_and_stock_queries(self):
        profile = resolve_boot('xt1-552', overlays=())
        with tempfile.TemporaryDirectory() as directory:
            payload, symbols, _ = self.build_payload(directory)
            harness = FirmwareHarness(
                profile=profile,
                sections=('stream-0016025c', 'stream-0038025c'),
                ram_fixture=(), payloads=((PAYLOAD_BASE, payload),),
            )
            self.addCleanup(harness.board.close)
            self.assertEqual(harness.read(XT1_ENTRY, 4), struct.pack('<I', XT1_ENTRY_WORD))
            gate = symbols['x70_settings_availability_gate']
            registry_probe = symbols['xt1_availability_registry_probe']
            mod_probe = symbols['xt1_availability_mod_probe']
            initial = {f'r{i}': 0x44000000 + i for i in range(4, 12)}

            def reset_probes(reason):
                harness.replace_payload(registry_probe, bytes(8), reason=f'reset registry probe {reason}')
                harness.replace_payload(mod_probe, bytes(8), reason=f'reset mod probe {reason}')

            # Registered mod ids, including one past the old 256-id span.
            for setting in (0x7000, 0x7100):
                reset_probes(f'before registered id {setting:#x}')
                result = harness.call(gate, (setting, 0x12), max_instructions=1000,
                                      registers=initial)
                self.assertTrue(result['returned'], result)
                self.assertIsNone(result['failure'], result)
                self.assertEqual(result['return_value'], 0x45)
                self.assertEqual(harness.read(registry_probe, 4), struct.pack('<I', setting))
                self.assertEqual(harness.read(mod_probe, 8), struct.pack('<2I', setting, 0x12))
                for register, value in initial.items():
                    self.assertEqual(result['registers'][register], value)

            # A stock parent (5 is the Q menu) and an id past the reserved span
            # reach the mod dispatcher, which owns mod rows under stock parents
            # and falls back to stock itself, without asking the registry.
            for setting in (5, 0x8000):
                reset_probes(f'before id {setting:#x}')
                result = harness.call(gate, (setting, 0x180), max_instructions=1000,
                                      registers=initial)
                self.assertTrue(result['returned'], result)
                self.assertEqual(result['return_value'], 0x45)
                self.assertEqual(harness.read(registry_probe, 8), bytes(8))
                self.assertEqual(harness.read(mod_probe, 8), struct.pack('<2I', setting, 0x180))

            stopped = []

            def capture_stock_entry(context):
                sp = context.reg('sp')
                stopped.append(dict(
                    setting_id=context.reg('r0'),
                    key=context.reg('r1'),
                    sp=sp,
                    frame=struct.unpack('<9I', context.read(sp, 36)),
                ))

            harness.stop_at(XT1_ENTRY + 4, capture_stock_entry,
                            label='stop at the real XT1 availability body after its prologue')
            reset_probes('before the native fallback')
            result = harness.call(gate, (0x7001, 0x3), max_instructions=1000,
                                  registers=initial)
            self.assertFalse(result['returned'], result)
            self.assertIsNone(result['failure'], result)
            self.assertEqual(result['stop']['pc'], XT1_ENTRY + 4)
            self.assertEqual((stopped[0]['setting_id'], stopped[0]['key']), (0x7001, 0x3))
            # Nine pushed words: the caller's stack was 8-byte aligned, as stock's
            # own push leaves it before its sub sp,sp,#0x34.
            self.assertEqual((stopped[0]['sp'] + 36) & 7, 0)
            # The replayed push is the X-T1's own {r4-r10,fp,lr}.
            self.assertEqual(stopped[0]['frame'],
                             tuple(initial[f'r{i}'] for i in range(4, 12))
                             + (result['return_address'],))
            self.assertEqual(harness.read(registry_probe, 4), struct.pack('<I', 0x7001))
            self.assertEqual(harness.read(mod_probe, 8), bytes(8))


if __name__ == '__main__':
    unittest.main()
