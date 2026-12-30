"""The X-T1 translate entry gate replays the X-T1 entry push, not the X70 one."""
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

from elftools.elf.elffile import ELFFile

from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
from decomp.tools import build
from decomp.tools import stock_code
from decomp.tools import mod_port

ROOT = Path(__file__).resolve().parents[5]
RESOURCES = Path(__file__).resolve().parents[1]
X70_ENTRY_WORD = 0xe92d48f0  # push {r4-r7,r11,lr}
XT1_ENTRY_WORD = 0xe92d4870  # push {r4-r6,r11,lr}


class XT1TranslateEntryTests(unittest.TestCase):
    def assemble(self, source, output):
        command = [build.CC, '-c', '-x', 'assembler-with-cpp', '-marm', '-mcpu=cortex-r4',
                   '-I', str(ROOT / 'decomp/mods/include'), str(source), '-o', str(output)]
        result = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        with output.open('rb') as stream:
            section = ELFFile(stream).get_section_by_name('.text.x70_resources_translate_stock')
            words = struct.unpack('<' + 'I' * (section.data_size // 4), section.data())
        _, hooks = mod_port.object_inputs(output)
        hook, = hooks
        return words, hook

    def test_xt1_target_selects_the_xt1_source(self):
        manifest = json.loads((RESOURCES / 'lib.json').read_text())
        sources = manifest['target_sources']['xt1-552']
        self.assertIn('translate_hooks_xt1.S', sources)
        self.assertNotIn('translate_hooks.S', sources)

    def test_stock_path_replays_the_xt1_push_and_the_hook_verifies_on_xt1(self):
        with tempfile.TemporaryDirectory() as directory:
            words, hook = self.assemble(RESOURCES / 'translate_hooks_xt1.S',
                                        Path(directory) / 'translate.o')
        self.assertEqual(words[0], XT1_ENTRY_WORD)
        self.assertEqual(hook['name'], 'x70_resources_translate_setting')
        self.assertEqual(hook['site'], ('ui_translate_setting_value', 0))
        self.assertEqual((hook['expected'], hook['target_word']), (X70_ENTRY_WORD, XT1_ENTRY_WORD))
        xt1 = StockInputs('xt1-552')
        x70 = StockInputs('x70-110')
        verified = mod_port.verify_hook(hook, xt1.rows, x70.read, xt1.read)
        self.assertEqual((verified['x70_word'], verified['stock_word'], verified['expected_word']),
                         (X70_ENTRY_WORD, XT1_ENTRY_WORD, XT1_ENTRY_WORD))
        plain = {key: value for key, value in hook.items() if key != 'target_word'}
        with self.assertRaisesRegex(stock_code.SymbolError, 'instruction changed'):
            mod_port.verify_hook(plain, xt1.rows, x70.read, xt1.read)


if __name__ == '__main__':
    unittest.main()
