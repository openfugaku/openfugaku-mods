"""Run XT1 mode-flag gates against the registered XT1 stock instructions."""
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
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
from tools.emulator.prepare.harness import FirmwareHarness


XT1_SET = 0x00824c44
XT1_CLEAR = 0x00824c80
XT1_IS_SET = 0x00824be0
XT1_ENTRY_WORD = 0xe92d4830
FLAG_WORD = 0x00c46238
PAYLOAD_BASE = 0x004d0000

FIXTURE_ASM = r"""
.syntax unified
.arm

.section .text.xt1_mode_flag_test_stubs,"ax",%progbits
.balign 4
.global x70_mod_setting_is_registered
.type x70_mod_setting_is_registered,%function
x70_mod_setting_is_registered:
    ldr r2, =xt1_mode_flag_registry_probe
    str r0, [r2, #0]
    mov r3, sp
    and r3, r3, #7
    str r3, [r2, #4]
    cmp r0, #0x7000
    moveq r0, #1
    movne r0, #0
    bx lr
.size x70_mod_setting_is_registered,.-x70_mod_setting_is_registered

.section .data.xt1_mode_flag_test,"aw",%progbits
.balign 4
.global xt1_mode_flag_registry_probe
xt1_mode_flag_registry_probe:
    .space 8
"""

LINKER_SCRIPT = f"""
OUTPUT_FORMAT(elf32-littlearm)
OUTPUT_ARCH(arm)
ENTRY(x70_settings_mode_flag_set_gate)
SECTIONS
{{
    . = {PAYLOAD_BASE:#x};
    .text.set_gate : {{ KEEP(*(.text.x70_settings_mode_flag_set_gate)) }}
    .text.clear_gate : {{ KEEP(*(.text.x70_settings_mode_flag_clear_gate)) }}
    . = ALIGN(4);
    .text.xt1_mode_flag_test_stubs : {{ KEEP(*(.text.xt1_mode_flag_test_stubs)) }}
    . = ALIGN(4);
    .data.xt1_mode_flag_test : {{ KEEP(*(.data.xt1_mode_flag_test)) }}
    /DISCARD/ : {{ *(.x70mod*) *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) *(.comment) }}
}}
"""


class Xt1ModeFlagGateHarnessTests(unittest.TestCase):
    def target(self, firmware_id):
        return json.loads(
            (ROOT / 'decomp/mods/targets' / f'{firmware_id}.json').read_text()
        )

    def selected_mode_flag_library(self, firmware_id):
        target = self.target(firmware_id)
        libraries = mod.resolve_libs(
            [{'name': 'mode-flag-gate-test', 'libs': ['resources/settings']}],
            target=target, compiler_runtime=None,
        )
        matches = [library for library in libraries
                   if library['library'].startswith('resources/settings-mode-flags-')]
        if firmware_id == 'xt1-552':
            self.assertEqual(len(matches), 1)
            self.assertEqual(matches[0]['library'], 'resources/settings-mode-flags-xt1')
            return matches[0]
        self.assertEqual(matches, [])
        return None

    def build_payload(self, directory):
        gate_library = self.selected_mode_flag_library('xt1-552')
        source = gate_library['sources'][0]
        fixture = Path(directory) / 'xt1_mode_flag_test_stubs.S'
        fixture.write_text(FIXTURE_ASM)
        script = Path(directory) / 'xt1_mode_flag_test.ld'
        script.write_text(LINKER_SCRIPT)
        objects = []
        for source_path, name in ((source, 'mode_flag_gate.o'),
                                  (fixture, 'test_stubs.o')):
            output = Path(directory) / name
            command = [
                build.CC, '-c', '-x', 'assembler-with-cpp', '-marm',
                '-mcpu=cortex-r4', '-I', str(ROOT / 'decomp/mods/include'),
                '-I', str(SETTINGS / 'include'), '-I', str(RESOURCES / 'include'), "-I", str(SETTINGS.parent / 'json/include'), str(source_path), '-o', str(output),
            ]
            compiled = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
            objects.append(output)

        linked = Path(directory) / 'xt1_mode_flag_test.elf'
        link_result = subprocess.run(
            [build.LD, '-T', str(script), '-o', str(linked), str(objects[0]),
             str(objects[1]), f'--defsym=ui_setting_mode_flag_set={XT1_SET:#x}',
             f'--defsym=ui_setting_mode_flag_clear={XT1_CLEAR:#x}'],
            capture_output=True, text=True,
        )
        self.assertEqual(link_result.returncode, 0,
                         link_result.stdout + link_result.stderr)

        image = Path(directory) / 'xt1_mode_flag_test.bin'
        copied = subprocess.run([build.OBJCOPY, '-O', 'binary', str(linked), str(image)],
                                capture_output=True, text=True)
        self.assertEqual(copied.returncode, 0, copied.stdout + copied.stderr)
        with linked.open('rb') as stream:
            symbols = {
                symbol.name: int(symbol['st_value'])
                for symbol in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()
            }
        return image.read_bytes(), symbols, objects[0]

    def assert_gate_call(self, harness, address, setting_id, registers=None):
        result = harness.call(address, (setting_id,), max_instructions=100_000,
                              record_stores=True, registers=registers)
        self.assertTrue(result['returned'], result)
        self.assertIsNone(result['failure'], result)
        return result

    def assert_flag_word(self, harness, expected):
        self.assertEqual(struct.unpack('<I', harness.read(FLAG_WORD, 4))[0], expected)

    def test_xt1_only_gate_and_registered_id_dispatch(self):
        self.assertIsNone(self.selected_mode_flag_library('x70-110'))
        profile = resolve_boot('xt1-552', overlays=())
        with tempfile.TemporaryDirectory() as directory:
            payload, symbols, gate_object = self.build_payload(directory)
            source = StockInputs('x70-110')
            target = StockInputs('xt1-552')
            _, hooks = mod_port.object_inputs(gate_object)
            self.assertEqual(len(hooks), 2)
            for hook in hooks:
                mod_port.verify_hook(hook, target.rows, source.read, target.read)

            harness = FirmwareHarness(
                profile=profile,
                stock_units=('kernel0',),
                sections=('kernel0', 'stream-0016025c', 'stream-0038025c'),
                ram_fixture=(), payloads=((PAYLOAD_BASE, payload),),
            )
            self.addCleanup(harness.board.close)
            self.assertEqual(harness.read(XT1_SET, 4), struct.pack('<I', XT1_ENTRY_WORD))
            self.assertEqual(harness.read(XT1_CLEAR, 4), struct.pack('<I', XT1_ENTRY_WORD))
            set_gate = symbols['x70_settings_mode_flag_set_gate']
            clear_gate = symbols['x70_settings_mode_flag_clear_gate']
            registry_probe = symbols['xt1_mode_flag_registry_probe']

            # A registered reserved setting never reaches either native writer.
            harness.write(FLAG_WORD, struct.pack('<I', 0x85))
            caller_registers = {
                'r1': 0x11001100, 'r2': 0x22002200, 'r3': 0x33003300,
                'r4': 0x44004400, 'r5': 0x55005500, 'r6': 0x66006600,
                'r7': 0x77007700, 'r8': 0x88008800, 'r9': 0x99009900,
                'r10': 0xaa00aa00, 'r11': 0xbb00bb00, 'r12': 0xcc00cc00,
            }
            for gate in (set_gate, clear_gate):
                harness.replace_payload(registry_probe, bytes(8),
                                        reason='reset registry probe before registered-ID call')
                result = self.assert_gate_call(harness, gate, 0x7000,
                                               registers=caller_registers)
                self.assertEqual(result['registers']['r0'], 0x7000)
                for register, value in caller_registers.items():
                    self.assertEqual(result['registers'][register], value)
                self.assertEqual(harness.read(registry_probe, 8),
                                 struct.pack('<2I', 0x7000, 0))
                self.assertFalse(any(address < FLAG_WORD + 4 and
                                     FLAG_WORD < address + width
                                     for address, width, _value, _pc in result['stores']))
                self.assert_flag_word(harness, 0x85)

            # An unregistered in-range ID uses the real native fallback, including
            # XT1's stock compact-index-zero alias behavior for unsupported IDs.
            harness.write(FLAG_WORD, struct.pack('<I', 0x80))
            harness.replace_payload(registry_probe, bytes(8),
                                    reason='reset registry probe before unregistered-ID call')
            result = self.assert_gate_call(harness, set_gate, 0x7001)
            self.assertEqual(harness.read(registry_probe, 8), struct.pack('<2I', 0x7001, 0))
            self.assertTrue(any(address == FLAG_WORD and width == 4
                                for address, width, _value, _pc in result['stores']))
            self.assert_flag_word(harness, 0x81)
            self.assert_gate_call(harness, clear_gate, 0x7001)
            self.assert_flag_word(harness, 0x80)

            # IDs outside the reserved interval do not consult mod registration.
            # Both a normal low ID and a higher unsupported ID keep stock behavior.
            harness.replace_payload(registry_probe, bytes(8),
                                    reason='reset registry probe before ordinary-ID calls')
            harness.write(FLAG_WORD, bytes(4))
            self.assert_gate_call(harness, set_gate, 0x10)
            self.assertEqual(harness.read(registry_probe, 8), bytes(8))
            self.assertEqual(harness.call(XT1_IS_SET, (0x10,), max_instructions=10_000)
                             ['return_value'], 1)
            self.assert_gate_call(harness, clear_gate, 0x10)
            self.assertEqual(harness.call(XT1_IS_SET, (0x10,), max_instructions=10_000)
                             ['return_value'], 0)
            self.assert_flag_word(harness, 0)

            harness.write(FLAG_WORD, struct.pack('<I', 0x40))
            # 0x7200 is X70_MOD_SETTING_LIMIT: never allocated, never queried.
            self.assert_gate_call(harness, set_gate, 0x7200)
            self.assertEqual(harness.read(registry_probe, 8), bytes(8))
            self.assert_flag_word(harness, 0x41)
            self.assert_gate_call(harness, clear_gate, 0x7200)
            self.assert_flag_word(harness, 0x40)


if __name__ == '__main__':
    unittest.main()
