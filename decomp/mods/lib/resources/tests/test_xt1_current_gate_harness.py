"""Run the XT1 current-value gate and its native fallback on real stock bytes."""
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


XT1_ENTRY = 0x010770c8
XT1_ENTRY_WORD = 0xe92d4df0
PAYLOAD_BASE = 0x004d0000

FIXTURE_ASM = r"""
#include "x70_stock_choice_limits.h"
.syntax unified
.arm

.section .text.xt1_current_test_stubs,"ax",%progbits
.balign 4
.global x70_mod_setting_gate_owns
.type x70_mod_setting_gate_owns,%function
x70_mod_setting_gate_owns:
    ldr r2, =xt1_current_registry_probe
    str r0, [r2, #0]
    mov r3, sp
    and r3, r3, #7
    str r3, [r2, #4]
    cmp r0, #0x7000
    cmpne r0, #0x7100
    moveq r0, #1
    movne r0, #0
    bx lr
.size x70_mod_setting_gate_owns,.-x70_mod_setting_gate_owns

.global x70_mod_setting_current
.type x70_mod_setting_current,%function
x70_mod_setting_current:
    ldr r2, =xt1_current_mod_probe
    str r0, [r2, #0]
    mov r0, #0x45
    bx lr
.size x70_mod_setting_current,.-x70_mod_setting_current

.global x70_stock_override_current
.type x70_stock_override_current,%function
x70_stock_override_current:
    ldr r2, =xt1_current_override_probe
    str r0, [r2, #0]
    mov r0, #0x6b
    bx lr
.size x70_stock_override_current,.-x70_stock_override_current

.section .data.xt1_current_test,"aw",%progbits
.balign 4
.global x70_stock_override_ids
x70_stock_override_ids:
    .rept X70_STOCK_CHOICE_CAPACITY
    .word 0
    .endr
.global xt1_current_registry_probe
xt1_current_registry_probe:
    .space 8
.global xt1_current_mod_probe
xt1_current_mod_probe:
    .space 4
.global xt1_current_override_probe
xt1_current_override_probe:
    .space 4
"""

LINKER_SCRIPT = f"""
OUTPUT_FORMAT(elf32-littlearm)
OUTPUT_ARCH(arm)
ENTRY(x70_settings_current_gate)
SECTIONS
{{
    . = {PAYLOAD_BASE:#x};
    .text.gate : {{ KEEP(*(.text.x70_settings_current_gate)) }}
    . = ALIGN(4);
    .text.xt1_current_test_stubs : {{ KEEP(*(.text.xt1_current_test_stubs)) }}
    . = ALIGN(4);
    .data.xt1_current_test : {{ KEEP(*(.data.xt1_current_test)) }}
    /DISCARD/ : {{ *(.x70mod*) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) *(.comment) }}
}}
"""


class Xt1CurrentGateHarnessTests(unittest.TestCase):
    def target(self, firmware_id):
        return json.loads(
            (ROOT / 'decomp/mods/targets' / f'{firmware_id}.json').read_text()
        )

    def selected_current_library(self, firmware_id):
        target = self.target(firmware_id)
        libraries = mod.resolve_libs(
            [{'name': 'current-gate-test', 'libs': ['resources/settings']}],
            target=target, compiler_runtime=None,
        )
        matches = [library for library in libraries
                   if library['library'].startswith(('resources/settings-current-',
                                                     'resources/settings-gates-'))]
        self.assertEqual(len(matches), 1)
        return matches[0]

    def build_payload(self, directory):
        gate_library = self.selected_current_library('xt1-552')
        source = gate_library['sources'][0]
        fixture = Path(directory) / 'xt1_current_test_stubs.S'
        fixture.write_text(FIXTURE_ASM)
        script = Path(directory) / 'xt1_current_test.ld'
        script.write_text(LINKER_SCRIPT)
        objects = []
        for source_path, name in ((source, 'current_gate.o'), (fixture, 'test_stubs.o')):
            output = Path(directory) / name
            command = [
                build.CC, '-c', '-x', 'assembler-with-cpp', '-marm',
                '-mcpu=cortex-r4', '-I', str(ROOT / 'decomp/mods/include'),
                '-I', str(SETTINGS / 'include'), '-I', str(RESOURCES / 'include'), "-I", str(SETTINGS.parent / 'json/include'), str(source_path), '-o', str(output),
            ]
            compiled = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
            objects.append(output)

        linked = Path(directory) / 'xt1_current_test.elf'
        link_result = subprocess.run(
            [build.LD, '-T', str(script), '-o', str(linked), str(objects[0]),
             str(objects[1]), f'--defsym=ui_setting_current_value={XT1_ENTRY:#x}'],
            capture_output=True, text=True,
        )
        self.assertEqual(link_result.returncode, 0,
                         link_result.stdout + link_result.stderr)

        image = Path(directory) / 'xt1_current_test.bin'
        copied = subprocess.run([build.OBJCOPY, '-O', 'binary', str(linked), str(image)],
                                capture_output=True, text=True)
        self.assertEqual(copied.returncode, 0, copied.stdout + copied.stderr)
        with linked.open('rb') as stream:
            symbols = {
                symbol.name: int(symbol['st_value'])
                for symbol in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()
            }
        return image.read_bytes(), symbols, objects[0]

    def test_target_selects_distinct_current_gates(self):
        self.assertEqual(self.selected_current_library('x70-110')['library'],
                         'resources/settings-current-x70')
        self.assertEqual(self.selected_current_library('xt1-552')['library'],
                         'resources/settings-gates-xt1')

    def test_xt1_registered_unregistered_stock_and_override_queries(self):
        profile = resolve_boot('xt1-552', overlays=())
        with tempfile.TemporaryDirectory() as directory:
            payload, symbols, gate_object = self.build_payload(directory)
            source = StockInputs('x70-110')
            target = StockInputs('xt1-552')
            _, hooks = mod_port.object_inputs(gate_object)
            self.assertEqual(len(hooks), 1)
            mod_port.verify_hook(hooks[0], target.rows, source.read, target.read)

            harness = FirmwareHarness(
                profile=profile,
                sections=('stream-0016025c', 'stream-0038025c'),
                ram_fixture=(), payloads=((PAYLOAD_BASE, payload),),
            )
            self.addCleanup(harness.board.close)
            self.assertEqual(harness.read(XT1_ENTRY, 4),
                             struct.pack('<I', XT1_ENTRY_WORD))
            gate = symbols['x70_settings_current_gate']
            registry_probe = symbols['xt1_current_registry_probe']
            mod_probe = symbols['xt1_current_mod_probe']
            override_probe = symbols['xt1_current_override_probe']
            initial = {f'r{i}': 0x44000000 + i for i in range(4, 12)}

            result = harness.call(gate, (0x7000,), max_instructions=1000,
                                  registers=initial)
            self.assertTrue(result['returned'], result)
            self.assertIsNone(result['failure'], result)
            self.assertEqual(result['return_value'], 0x45)
            self.assertEqual(harness.read(registry_probe, 8),
                             struct.pack('<2I', 0x7000, 0))
            self.assertEqual(harness.read(mod_probe, 4), struct.pack('<I', 0x7000))
            for register, value in initial.items():
                self.assertEqual(result['registers'][register], value)

            # A registered id past the old 256-id gate (0x70ff) is a mod id too.
            result = harness.call(gate, (0x7100,), max_instructions=1000,
                                  registers=initial)
            self.assertTrue(result['returned'], result)
            self.assertEqual(result['return_value'], 0x45)
            self.assertEqual(harness.read(mod_probe, 4), struct.pack('<I', 0x7100))

            harness.replace_payload(registry_probe, bytes(8),
                                    reason='reset registry probe before native fallback')
            harness.replace_payload(mod_probe, bytes(4),
                                    reason='reset mod probe before native fallback')
            stopped = []

            def capture_stock_entry(context):
                sp = context.reg('sp')
                stopped.append(dict(
                    pc=context.pc,
                    setting_id=context.reg('r0'),
                    sp=sp,
                    frame=struct.unpack('<8I', context.read(sp, 32)),
                ))

            harness.stop_at(XT1_ENTRY + 4, capture_stock_entry,
                            label='stop at the real XT1 current-value body after its prologue')
            result = harness.call(gate, (0x7001,), max_instructions=1000,
                                  registers=initial)
            self.assertFalse(result['returned'], result)
            self.assertIsNone(result['failure'], result)
            self.assertEqual(result['stop']['pc'], XT1_ENTRY + 4)
            self.assertEqual(stopped[0]['setting_id'], 0x7001)
            self.assertEqual(stopped[0]['sp'] & 7, 0)
            self.assertEqual(stopped[0]['frame'],
                             tuple(initial[f'r{i}'] for i in range(4, 9))
                             + (initial['r10'], initial['r11'], result['return_address']))
            self.assertEqual(harness.read(registry_probe, 8),
                             struct.pack('<2I', 0x7001, 0))
            self.assertEqual(harness.read(mod_probe, 4), bytes(4))

            harness.replace_payload(registry_probe, bytes(8),
                                    reason='reset registry probe before stock query')
            stopped.clear()
            result = harness.call(gate, (0x53,), max_instructions=1000,
                                  registers=initial)
            self.assertEqual(result['stop']['pc'], XT1_ENTRY + 4)
            self.assertEqual(stopped[0]['setting_id'], 0x53)
            self.assertEqual(harness.read(registry_probe, 8), bytes(8))

            harness.replace_payload(symbols['x70_stock_override_ids'],
                                    struct.pack('<I', 0x52),
                                    reason='enroll test stock override')
            result = harness.call(gate, (0x52,), max_instructions=1000,
                                  registers=initial)
            self.assertTrue(result['returned'], result)
            self.assertIsNone(result['failure'], result)
            self.assertEqual(result['return_value'], 0x6b)
            self.assertEqual(harness.read(override_probe, 4), struct.pack('<I', 0x52))
            self.assertEqual(harness.read(registry_probe, 8), bytes(8))


if __name__ == '__main__':
    unittest.main()
