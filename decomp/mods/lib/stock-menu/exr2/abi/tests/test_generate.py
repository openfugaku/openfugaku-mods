"""The EXR II menu ABI header follows the located node descriptor and cursor
layout, and x70_menu_types.h compiles its layout checks against it."""
from pathlib import Path
import runpy
import subprocess
import tempfile
import unittest

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError

HERE = Path(__file__).resolve().parents[1]
ROOT = HERE.parents[5]
generate = runpy.run_path(str(HERE / 'generate.py'))
header = generate['header']
CODES = {'identity_through': 0xb, 'ranges': [
    {'first': 0x10, 'last': 0x1f, 'shift': -2}, {'first': 0x48, 'last': 0x4b, 'shift': -3}]}

FIELDS = dict(menu_id=0, type_code=4, setting_id=8, rows_per_page=12, flags_word=16)


def descriptor(parent=0x14, record_bytes=32, **changes):
    value = dict(size=parent + 16, children_offset=parent + 4, records_offset=parent + 8,
                 child_bytes=8, record_bytes=record_bytes, end_key=0x7ffffffe,
                 fields=dict(FIELDS, parent_pointer=parent, item_array=parent + 4,
                             handlers_pointer=parent + 8))
    value.update(changes)
    return value


def cursor(saved=0xfd0, count=188, depth=0x1360, active=0x1368, status='reviewed', **changes):
    constants = dict(BASE=0x100000, NODE_OFFSET=0, START_OFFSET=8, SAVED_OFFSET=saved,
                     SAVED_STRIDE=4, SAVED_COUNT=count, DEPTH_OFFSET=depth, ACTIVE_OFFSET=active)
    constants.update(changes)
    return dict(status=status, constants=constants)


def defines(text):
    return {line.split()[1]: ' '.join(line.split()[2:]) for line in text.splitlines()
            if line.startswith('#define X70_MENU_') and '(' not in line.split()[1]}


class HeaderTests(unittest.TestCase):
    def test_36_byte_node_and_188_root_cursor(self):
        text = header('body', descriptor(), cursor())
        self.assertEqual(defines(text), {
            'X70_MENU_ABI_H': '', 'X70_MENU_POINTER_BYTES': '4', 'X70_MENU_NODE_TARGET_FIELDS': '',
            'X70_MENU_NODE_BYTES': '0x24', 'X70_MENU_RECORD_WORDS': '8',
            'X70_MENU_CURSOR_STATUS_WORDS': '1000', 'X70_MENU_CURSOR_ROOTS': '188',
            'X70_MENU_CURSOR_HISTORY': '10', 'X70_MENU_CURSOR_TARGET_FIELDS': '',
            'X70_MENU_CURSOR_ACTIVE': '0x1368',
            'X70_MENU_CHECK_ICON': '0x3c5u', 'X70_MENU_UNCHECK_ICON': '0x665u'})
        self.assertIn('    FM_HOOK_WORD((unsigned int)&node + offset, value, expected, phase)\n', text)
        self.assertNotIn('FM_HOOK_WORD_AT', text)

    def test_44_byte_node_pads_before_its_parent_and_shifts_node_words(self):
        # X20 1.03: parent +0x1c, 16-byte records, saved keys +0x160 for 126 roots.
        text = header('body', descriptor(parent=0x1c, record_bytes=16),
                      cursor(saved=0x160, count=126, depth=0x3f8, active=0x400))
        values = defines(text)
        self.assertEqual(values['X70_MENU_NODE_TARGET_FIELDS'], 'int unknown_14; int unknown_18;')
        self.assertEqual((values['X70_MENU_NODE_BYTES'], values['X70_MENU_RECORD_WORDS']), ('0x2c', '4'))
        self.assertEqual((values['X70_MENU_CURSOR_STATUS_WORDS'], values['X70_MENU_CURSOR_ROOTS'],
                          values['X70_MENU_CURSOR_HISTORY'], values['X70_MENU_CURSOR_ACTIVE']),
                         ('76', '126', '10', '0x400'))
        self.assertIn('(unsigned int)&node + offset, (unsigned int)&node + offset + 8,', text)

    def test_words_between_depth_and_active_are_cursor_padding(self):
        values = defines(header('body', descriptor(), cursor(active=0x1370)))
        self.assertEqual(values['X70_MENU_CURSOR_TARGET_FIELDS'], 'int unknown_1368; int unknown_136c;')

    def test_x100t_check_box_icons_differ_from_the_x70(self):
        # The X100T's resource name lookup compares 0xff0002d1 and 0xff000b9f
        # (0x008ee894, 0x008fb8b8); other bodies keep the X70's 0x3c5 and 0x665.
        x100t = defines(header('x100t-111', descriptor(), cursor()))
        self.assertEqual((x100t['X70_MENU_CHECK_ICON'], x100t['X70_MENU_UNCHECK_ICON']),
                         ('0x2d1u', '0xb9fu'))
        x70 = defines(header('x70-110', descriptor(), cursor()))
        self.assertEqual((x70['X70_MENU_CHECK_ICON'], x70['X70_MENU_UNCHECK_ICON']),
                         ('0x3c5u', '0x665u'))

    def test_unsupported_facts_refuse(self):
        cases = {
            'not an ILP32 node': (descriptor(pointer_bytes=8), cursor()),
            'narrower than a word': (descriptor(field_bytes=dict(menu_id=2)), cursor()),
            'five X70 words': (descriptor(fields=dict(descriptor()['fields'], type_code=2)), cursor()),
            'do not follow its parent': (descriptor(records_offset=0x20), cursor()),
            'value word': (descriptor(size=0x28), cursor()),
            'key/node pairs': (descriptor(child_bytes=16), cursor()),
            'whole words': (descriptor(record_bytes=18), cursor()),
            'no reviewed': (descriptor(), cursor(status='incomplete')),
            'stride': (descriptor(), cursor(SAVED_STRIDE=8)),
            'whole history positions': (descriptor(), cursor(depth=0x1364)),
            'follow its depth': (descriptor(), cursor(active=0x1364)),
        }
        for message, (node, layout) in cases.items():
            with self.subTest(message), self.assertRaisesRegex(StockInputError, message):
                header('body', node, layout)


    def test_event_code_map_must_ascend(self):
        with self.assertRaisesRegex(StockInputError, 'ascend'):
            header('body', descriptor(), cursor(), dict(CODES, ranges=CODES['ranges'][::-1]))

    def test_only_the_x20_maps_its_event_codes(self):
        self.assertEqual(generate['event_codes']('x20-103'), CODES)
        for firmware in ('x30-103', 'x70-110', 'xt1-552'):
            self.assertIsNone(generate['event_codes'](firmware), firmware)


class CompiledLayoutTests(unittest.TestCase):
    """x70_menu_types.h's node size and active-offset checks hold for 32-bit ARM."""

    def compile(self, text, body='int check(void) { return 0; }'):
        with tempfile.TemporaryDirectory(prefix='menu-abi-') as temporary:
            directory = Path(temporary)
            (directory / 'fm_menu_abi.h').write_text(text)
            source = f'#include "x70_menu_types.h"\n{body}\n'
            return subprocess.run(
                [str(ROOT / 'tools/host-cc/cc'), '--target=armv7a-none-eabi', '-std=c11', '-fsyntax-only',
                 f'-I{directory}', f'-I{HERE / "include"}', f'-I{ROOT / "decomp/mods/lib/menu/include"}',
                 f'-I{ROOT / "decomp/mods/lib/resources/include"}', '-x', 'c', '-'],
                input=source, text=True, capture_output=True)

    def test_generated_layouts_satisfy_the_types_header(self):
        for name, node, layout in (
                ('36-byte', descriptor(), cursor()),
                ('44-byte', descriptor(parent=0x1c, record_bytes=16),
                 cursor(saved=0x160, count=126, depth=0x3f8, active=0x400)),
                ('padded cursor', descriptor(), cursor(active=0x1370))):
            with self.subTest(name):
                result = self.compile(header('body', node, layout))
                self.assertEqual(result.returncode, 0, result.stderr)

    def test_event_codes_translate_or_fail_to_compile(self):
        def assertion(x70, body):
            return f'_Static_assert(X70_MENU_CODE({x70:#x}) == {body:#x}, "code");'

        same = [(code, code) for code in (1, 0xb, 0x10, 0x1f, 0x48)]
        moved = [(1, 1), (0xb, 0xb), (0x10, 0xe), (0x15, 0x13), (0x17, 0x15), (0x1f, 0x1d),
                 (0x48, 0x45), (0x4b, 0x48)]
        for codes, pairs in ((None, same), (CODES, moved)):
            text = header('body', descriptor(), cursor(), codes)
            result = self.compile(text, ' '.join(assertion(*pair) for pair in pairs))
            self.assertEqual(result.returncode, 0, result.stderr)
        for unmapped in (0xc, 0xf, 0x20, 0x47, 0x4c):
            with self.subTest(hex(unmapped)):
                self.assertNotEqual(self.compile(text, f'int code = X70_MENU_CODE({unmapped:#x});').returncode, 0)


if __name__ == '__main__':
    unittest.main()
