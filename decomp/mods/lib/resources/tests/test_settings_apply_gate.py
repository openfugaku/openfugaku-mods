"""Target-aware settings apply-gate source selection and ARM assembly checks."""
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[5]
RESOURCES = Path(__file__).resolve().parents[1]
SETTINGS = RESOURCES / 'settings'

from decomp.tools import build
from decomp.tools import stock_code
from decomp.mods.lib.resources.settings import generate_apply_gate
from decomp.tools import modassets
from decomp.tools import mod_port
from elftools.elf.elffile import ELFFile
from tools import stock_facts


X70_ENTRY_WORD = 0xe92d4df0
XT1_ENTRY_WORD = 0xe92d49f0
X70_COMPATIBLE = ('x70-110', 'xe2-411', 'xe2s-111', 'xt10-131', 'x100t-111')
SUPPORTED_IDS = frozenset((*X70_COMPATIBLE, 'xt1-552', 'x30-103', 'xpro1-382'))


class SettingsApplyGateTests(unittest.TestCase):
    def target(self, firmware_id):
        return json.loads(
            (ROOT / 'decomp/mods/targets' / f'{firmware_id}.json').read_text()
        )

    def assemble(self, source, output, expected_push):
        command = [
            build.CC, '-c', '-x', 'assembler-with-cpp', '-marm', '-mcpu=cortex-r4',
            '-I', str(ROOT / 'decomp/mods/include'),
            '-I', str(SETTINGS / 'include'), '-I', str(RESOURCES / 'include'), "-I", str(SETTINGS.parent / 'json/include'), str(source), '-o', str(output),
        ]
        result = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        with output.open('rb') as stream:
            elf = ELFFile(stream)
            section = elf.get_section_by_name('.text.x70_settings_apply_gate')
            self.assertIsNotNone(section)
            words = struct.unpack('<' + 'I' * (section.data_size // 4), section.data())
        self.assertEqual(words.count(expected_push), 2)
        _, hooks = mod_port.object_inputs(output)
        self.assertEqual(len(hooks), 1)
        hook, = hooks
        self.assertEqual(hook['kind'], 5)
        self.assertEqual(hook['name'], 'x70_settings_apply_gate')
        self.assertEqual(hook['site'], ('ui_apply_setting', 0))
        # The source-side expected word remains the verified X70 entry even
        # for the authored XT1 trampoline implementation.
        self.assertEqual(hook['expected'], X70_ENTRY_WORD)
        return hook

    def test_registered_x70_compatible_targets_select_the_x70_gate(self):
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory)
            for firmware_id in X70_COMPATIBLE:
                with self.subTest(firmware=firmware_id):
                    target = self.target(firmware_id)
                    output = out / firmware_id
                    inputs = generate_apply_gate.generate(output, target)
                    source = output / 'settings_apply_gate.generated.S'
                    self.assertTrue(source.is_file())
                    self.assertIn(
                        'decomp/mods/lib/resources/settings/settings_apply_gate_x70.inc.S',
                        inputs,
                    )
                    self.assertIn('r4-r8,r10,r11,lr', source.read_text())
                    self.assertIn('0xe92d4df0', source.read_text())
                    stock = generate_apply_gate.StockInputs(firmware_id)
                    self.assertEqual(stock.word(stock.symbol('ui_apply_setting')),
                                     X70_ENTRY_WORD)

    def test_modassets_compiles_generated_x70_gate_source(self):
        target = self.target('x70-110')
        with tempfile.TemporaryDirectory() as directory:
            generated = Path(directory) / 'generated'
            result = modassets.generate(SETTINGS, generated, target=target)
            sources = [path for path in result['sources']
                       if path.name == 'settings_apply_gate.generated.S']
            self.assertEqual(len(sources), 1)
            self.assemble(sources[0], Path(directory) / 'gate.o', X70_ENTRY_WORD)

    def test_xt1_gate_hooks_its_own_entry_and_replays_its_push(self):
        target = self.target('xt1-552')
        with tempfile.TemporaryDirectory() as directory:
            generated = Path(directory) / 'generated'
            result = modassets.generate(SETTINGS, generated, target=target)
            sources = [path for path in result['sources']
                       if path.name == 'settings_apply_gate.generated.S']
            self.assertEqual(len(sources), 1)
            source = sources[0]
            self.assertIn(
                'decomp/mods/lib/resources/settings/settings_apply_gate_xt1.inc.S',
                result['inputs'],
            )
            self.assertIn('generate_apply_gate.py', result['inputs'])
            self.assertIn(stock_facts.facts_input('xt1-552'), result['inputs'])
            self.assertIn('firmware/xt1/5.52/firmware.json', result['inputs'])
            self.assertIn('@target', result['inputs'])
            self.assertIn('r4-r8,r11,lr', source.read_text())
            output = Path(directory) / 'xt1-gate.o'
            hook = self.assemble(source, output, XT1_ENTRY_WORD)
            self.assertEqual(hook['target_word'], XT1_ENTRY_WORD)
            with output.open('rb') as stream:
                names = {symbol.name for symbol in
                         ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
            # Mods call the stock path by the name every other body exports.
            self.assertIn('x70_settings_apply_stock', names)
            xt1 = generate_apply_gate.StockInputs('xt1-552')
            x70 = generate_apply_gate.StockInputs('x70-110')
            verified = mod_port.verify_hook(hook, xt1.rows, x70.read, xt1.read)
            self.assertEqual((verified['x70_word'], verified['stock_word'], verified['expected_word']),
                             (X70_ENTRY_WORD, XT1_ENTRY_WORD, XT1_ENTRY_WORD))
            plain = {key: value for key, value in hook.items() if key != 'target_word'}
            with self.assertRaisesRegex(stock_code.SymbolError, 'instruction changed'):
                mod_port.verify_hook(plain, xt1.rows, x70.read, xt1.read)

    def test_x30_template_hooks_the_shared_frame_setup_after_the_stock_push(self):
        source = SETTINGS / 'settings_apply_gate_x30.inc.S'
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / 'x30-gate.o'
            command = [build.CC, '-c', '-x', 'assembler-with-cpp', '-marm', '-mcpu=cortex-r4',
                       '-I', str(ROOT / 'decomp/mods/include'), '-I', str(SETTINGS / 'include'), '-I', str(RESOURCES / 'include'), "-I", str(SETTINGS.parent / 'json/include'),
                       str(source), '-o', str(output)]
            result = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            _, hooks = mod_port.object_inputs(output)
        hook, = hooks
        self.assertEqual((hook['kind'], hook['site'], hook['expected']),
                         (5, ('ui_apply_setting', 4), 0xe28db01c))
        x30 = generate_apply_gate.StockInputs('x30-103')
        x70 = generate_apply_gate.StockInputs('x70-110')
        # X30 main 0x010bc388: push {r3-r8,fp,lr}; add fp,sp,#0x1c.
        self.assertEqual(x30.read(0x010bc388, 8), struct.pack('<2I', 0xe92d49f8, 0xe28db01c))
        self.assertEqual(x70.word(0x01082804), 0xe28db01c)
        rows = {'ui_apply_setting': dict(name='ui_apply_setting', kind='function',
            x70_address=hex(0x01082800), other_address=hex(0x010bc388),
            x70_ranges=json.dumps([[0x01082800, 0x0108287c]]),
            other_ranges=json.dumps([[0x010bc388, 0x010bc3ec]]),
            x70_unit='main', other_unit='main')}
        record = mod_port.verify_hook(hook, rows, x70.read, x30.read)
        self.assertEqual((record['address'], record['stock_word']), (0x010bc38c, 0xe28db01c))

    def test_xpro1_template_hooks_the_frame_setup_with_paired_target_word(self):
        source = SETTINGS / 'settings_apply_gate_exrpro.inc.S'
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / 'exrpro-gate.o'
            command = [build.CC, '-c', '-x', 'assembler-with-cpp', '-marm', '-mcpu=cortex-r4',
                       '-I', str(ROOT / 'decomp/mods/include'), '-I', str(SETTINGS / 'include'),
                       str(source), '-o', str(output)]
            result = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            _, hooks = mod_port.object_inputs(output)
        hook, = hooks
        # X-Pro1's +4 frame setup (0xe28db018) differs from X70's (0xe28db01c),
        # so the gate carries a paired target word for the changed instruction.
        self.assertEqual((hook['kind'], hook['site'], hook['expected'], hook['target_word']),
                         (5, ('ui_apply_setting', 4), 0xe28db01c, 0xe28db018))
        xpro1 = generate_apply_gate.StockInputs('xpro1-382')
        x70 = generate_apply_gate.StockInputs('x70-110')
        # X-Pro1 main 0x00f22e00: push {r4-r8,fp,lr}; add fp,sp,#0x18.
        self.assertEqual(xpro1.read(0x00f22e00, 8), struct.pack('<2I', 0xe92d49f0, 0xe28db018))
        self.assertEqual(x70.read(0x01082800, 8), struct.pack('<2I', 0xe92d4df0, 0xe28db01c))
        rows = {'ui_apply_setting': dict(name='ui_apply_setting', kind='function',
            x70_address=hex(0x01082800), other_address=hex(0x00f22e00),
            x70_ranges=json.dumps([[0x01082800, 0x0108287c]]),
            other_ranges=json.dumps([[0x00f22e00, 0x00f22e4c]]),
            x70_unit='main', other_unit='main')}
        record = mod_port.verify_hook(hook, rows, x70.read, xpro1.read)
        self.assertEqual((record['address'], record['stock_word']), (0x00f22e04, 0xe28db018))

    def test_xpro1_generator_selects_the_exrpro_apply_gate(self):
        target = self.target('xpro1-382')
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            inputs = generate_apply_gate.generate(output, target)
            source = (output / 'settings_apply_gate.generated.S').read_text()
        self.assertIn(
            'decomp/mods/lib/resources/settings/settings_apply_gate_exrpro.inc.S',
            inputs,
        )
        self.assertIn(stock_facts.facts_input('xpro1-382'), inputs)
        self.assertIn('decomp/mods/targets/xpro1-382.json', inputs)
        # The gate hooks the +4 frame setup with its paired target word, since
        # both the entry push and the +4 instruction differ from X70.
        self.assertIn('ui_apply_setting+4', source)
        self.assertIn('0xe28db018', source)
        xpro1 = generate_apply_gate.StockInputs('xpro1-382')
        self.assertEqual(xpro1.word(xpro1.symbol('ui_apply_setting')), 0xe92d49f0)
        self.assertEqual(xpro1.word(xpro1.symbol('ui_apply_setting') + 4), 0xe28db018)

    def test_x30_gate_refuses_without_its_structural_apply_fact(self):
        x30 = generate_apply_gate.StockInputs('x30-103')
        fact = (x30.document.get('facts', {}).get('mod_symbols', {}).get('value', {})
                .get('symbols', {}).get('ui_apply_setting'))
        if fact and fact.get('evidence', {}).get('locator') == 'setting_apply.structural':
            self.skipTest('X30 facts already carry the structural apply fact')
        with tempfile.TemporaryDirectory() as directory, \
                self.assertRaises(generate_apply_gate.ApplyGateError):
            generate_apply_gate.generate(Path(directory), self.target('x30-103'))

    def test_unverified_target_ids_are_never_defaulted_to_x70(self):
        targets = sorted((ROOT / 'decomp/mods/targets').glob('*.json'))
        for path in targets:
            if path.suffix == '.md':
                continue
            target = json.loads(path.read_text())
            firmware_id = target['firmware']
            if firmware_id in SUPPORTED_IDS or generate_apply_gate._translate_form(target):
                continue
            with self.subTest(firmware=firmware_id):
                with tempfile.TemporaryDirectory() as directory:
                    with self.assertRaisesRegex(
                            generate_apply_gate.ApplyGateError,
                            'No checked settings apply gate implementation'):
                        generate_apply_gate.generate(Path(directory), target)

    def test_translate_form_targets_get_no_assembly_gate(self):
        target = self.target('x20-103')
        with tempfile.TemporaryDirectory() as directory:
            inputs = generate_apply_gate.generate(Path(directory), target)
            source = (Path(directory) / 'settings_apply_gate.generated.S').read_text()
        self.assertNotIn('fm_hook', source)
        self.assertEqual(list(inputs), [stock_facts.facts_input('x20-103')])

    def test_shared_static_settings_gates_leave_target_entries_out(self):
        source = (RESOURCES / 'settings_hooks.S').read_text()
        self.assertNotIn('fm_hook_insn ui_apply_setting,', source)
        self.assertNotIn('fm_hook_insn ui_setting_current_value,', source)
        self.assertIn('fm_hook_insn ui_setting_set_current_profile_value,', source)
        self.assertIn('fm_hook_insn overlay_choice_setting_available,', source)
        self.assertIn('fm_hook_insn ui_setting_lookup_available,', source)


if __name__ == '__main__':
    unittest.main()
