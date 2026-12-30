"""Run the XT10 preview backend against checked stock menu data and cursor RAM."""
import struct
from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[5]
PREVIEW = ROOT / 'decomp/mods/lib/resources/settings-preview-xt10'

from decomp.tools import build
from emulator.boards.boot_profile import resolve_boot
from tools.emulator.prepare.harness import FirmwareHarness


PAYLOAD_BASE = 0x004d0000
CURSOR_BASE = 0x00cacc20
CURSOR_ACTIVE = 0x00cadf84
Q_ROOT_TABLE = 0x00b774e8
Q_ROOT_SLOT = 0xac
Q_ROOT_EXPECTED = 0x00aa8c50
ORDINARY_NODE = 0x00a9c710
Q_SELECTION = 0

LINKER_SCRIPT = f"""
OUTPUT_FORMAT(elf32-littlearm)
OUTPUT_ARCH(arm)
ENTRY(x70_settings_preview_context)
SECTIONS
{{
    . = {PAYLOAD_BASE:#x};
    .text : {{ *(.text .text.*) }}
    .rodata : {{ *(.rodata .rodata.*) }}
    .data : {{ *(.data .data.*) }}
    .bss : {{ *(.bss .bss.* COMMON) }}
    /DISCARD/ : {{ *(.ARM.attributes) *(.ARM.exidx*) *(.ARM.extab*) *(.comment) }}
}}
"""


class Xt10StockPreviewHarnessTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix='xt10-preview-harness-')
        directory = Path(cls.temporary.name)
        source = PREVIEW / 'preview_context.c'
        obj = directory / 'preview_context.o'
        linker_script = directory / 'preview.ld'
        elf_path = directory / 'preview.elf'
        binary_path = directory / 'preview.bin'

        flags = shlex.split(build.COMMON_FLAGS) + shlex.split(build.DEFAULT_FLAGS)
        compiled = subprocess.run([
            build.CC, *flags, '-std=gnu99', '-Wall', '-Wextra', '-Werror',
            '-ffreestanding', '-fno-builtin', '-fno-pic', '-fno-pie',
            '-c', str(source), '-o', str(obj),
        ], cwd=ROOT, capture_output=True, text=True)
        if compiled.returncode:
            raise AssertionError(compiled.stdout + compiled.stderr)

        linker_script.write_text(LINKER_SCRIPT)
        linked = subprocess.run(
            [build.LD, '-T', str(linker_script), '-o', str(elf_path), str(obj)],
            cwd=ROOT, capture_output=True, text=True)
        if linked.returncode:
            raise AssertionError(linked.stdout + linked.stderr)

        copied = subprocess.run(
            [build.OBJCOPY, '-O', 'binary', str(elf_path), str(binary_path)],
            cwd=ROOT, capture_output=True, text=True)
        if copied.returncode:
            raise AssertionError(copied.stdout + copied.stderr)

        with elf_path.open('rb') as stream:
            symbols = {
                symbol.name: int(symbol['st_value'])
                for symbol in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()
            }
        cls.context = symbols['x70_settings_preview_context']
        cls.is_ordinary = symbols['x70_settings_preview_is_ordinary']
        cls.payload = binary_path.read_bytes()

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def setUp(self):
        profile = resolve_boot('xt10-131', overlays=())
        self.harness = FirmwareHarness(
            profile=profile,
            sections=('stream-0016025c',),
            ram_fixture=((CURSOR_BASE, bytes(12)),
                         (CURSOR_ACTIVE, bytes(4)),
                         (CURSOR_ACTIVE + 4, bytes(4))),
            payloads=((PAYLOAD_BASE, self.payload),),
        )
        self.addCleanup(self.harness.board.close)

    def _word(self, address):
        return struct.unpack('<I', self.harness.read(address, 4))[0]

    def _descriptor(self, address):
        return struct.unpack('<9I', self.harness.read(address, 36))

    def _set_cursor(self, node, selection=0, active=1, adjacent_active=0):
        self.harness.write(CURSOR_BASE, struct.pack('<3I', node, 0, selection))
        self.harness.write(CURSOR_ACTIVE, struct.pack('<I', active))
        self.harness.write(CURSOR_ACTIVE + 4, struct.pack('<I', adjacent_active))

    def _call(self, function, setting_id):
        result = self.harness.call(function, (setting_id,), max_instructions=10000,
                                   record_stores=True)
        self.assertTrue(result['returned'], result)
        self.assertIsNone(result['failure'], result)
        self.assertEqual(result['stores'], [])
        return result['return_value']

    def test_stock_q_child_ordinary_and_active_cursor_offset(self):
        q_root = self._word(Q_ROOT_TABLE + 4 * Q_ROOT_SLOT)
        self.assertEqual(q_root, Q_ROOT_EXPECTED)
        q_descriptor = self._descriptor(q_root)
        self.assertEqual((q_descriptor[0], q_descriptor[3], q_descriptor[6]),
                         (Q_ROOT_SLOT, 16, 0x00b777d4))

        selected_key, selected_child = struct.unpack(
            '<2I', self.harness.read(q_descriptor[6] + Q_SELECTION * 8, 8))
        self.assertNotEqual(selected_key, 0x7ffffffe)
        self.assertNotEqual(selected_child, 0)
        selected_descriptor = self._descriptor(selected_child)
        selected_setting = selected_descriptor[2]

        self._set_cursor(q_root, Q_SELECTION)
        self.assertEqual(self._call(self.context, selected_setting), 2)
        self.assertEqual(self._call(self.is_ordinary, selected_setting), 0)

        ordinary_descriptor = self._descriptor(ORDINARY_NODE)
        self.assertEqual((ordinary_descriptor[0], ordinary_descriptor[2]), (0, 5))
        self._set_cursor(ORDINARY_NODE)
        self.assertEqual(self._call(self.context, ordinary_descriptor[2]), 1)
        self.assertEqual(self._call(self.is_ordinary, ordinary_descriptor[2]), 1)

        # The cursor's active word is at +0x1364. A set word immediately after
        # it must not make an inactive cursor appear active.
        self._set_cursor(ORDINARY_NODE, active=0, adjacent_active=1)
        self.assertEqual(self._call(self.context, ordinary_descriptor[2]), 0)
        self.assertEqual(self._call(self.is_ordinary, ordinary_descriptor[2]), 0)
        self._set_cursor(ORDINARY_NODE, active=1, adjacent_active=0)
        self.assertEqual(self._call(self.context, ordinary_descriptor[2]), 1)
        self.assertEqual(self._call(self.is_ordinary, ordinary_descriptor[2]), 1)


if __name__ == '__main__':
    unittest.main(verbosity=2)
