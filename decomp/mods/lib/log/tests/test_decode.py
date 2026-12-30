"""Committed vocabulary decodes reports without retained build artifacts."""
import importlib.util
from pathlib import Path
import struct
import unittest
from unittest.mock import Mock, patch
import tempfile
from elftools.elf.sections import Symbol

LIB = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('log_decode_source', LIB/'decode.py')
decode = importlib.util.module_from_spec(spec)
spec.loader.exec_module(decode)


class SourceDecodeTests(unittest.TestCase):
    def build_symbols(self, rows):
        symbols = [Symbol({'st_value': address, 'st_info': {'type': kind}}, name)
                   for address, name, kind in rows]
        table = Mock()
        table.iter_symbols.return_value = iter(symbols)
        elf = Mock()
        elf.get_section_by_name.return_value = table
        with tempfile.NamedTemporaryFile() as file, patch('elftools.elf.elffile.ELFFile', return_value=elf):
            build = decode.Build(file.name)
        self.addCleanup(build.close)
        elf.get_section_by_name.assert_called_once_with('.symtab')
        table.iter_symbols.assert_called_once_with()
        table.iter_symbols.side_effect = AssertionError('symbol table scanned after Build initialization')
        return build

    def test_names_ignore_compiler_anchors_and_arm_mapping_symbols(self):
        excluded = [(0x1234, name, kind) for name, kind in [
            ('.LANCHOR6', 'STT_NOTYPE'), ('.Lcallback', 'STT_FUNC'),
            ('$d', 'STT_NOTYPE'), ('$a', 'STT_NOTYPE'),
            ('a.c', 'STT_FILE'), ('.data', 'STT_SECTION'), ('', 'STT_OBJECT')]]
        build = self.build_symbols(excluded + [(0x1234, 'shape_aspect_item', 'STT_OBJECT')])
        event = next(i for i, row in enumerate(build.events) if row[0] == 'MenuCallback_Enter')
        record = next(build.records(decode.RECORD.pack(1, 42, 7, event, 0, 0x1234, 0, 0, 0, 0)))
        self.assertEqual(record['owner'], 'shape_aspect_item')
        self.assertEqual(self.build_symbols(excluded).name(0x1234), '0x1234')

    def test_names_preserve_type_length_and_lexical_alias_priority(self):
        cases = [
            ([('start', 'STT_NOTYPE'), ('aspect_apply', 'STT_FUNC')], 'aspect_apply'),
            ([('start', 'STT_NOTYPE'), ('aspect_item', 'STT_OBJECT')], 'aspect_item'),
            ([('long_function', 'STT_FUNC'), ('item', 'STT_OBJECT')], 'item'),
            ([('object', 'STT_OBJECT'), ('fun', 'STT_FUNC')], 'fun'),
            ([('bbb', 'STT_FUNC'), ('aaa', 'STT_OBJECT')], 'aaa'),
            ([('bbb', 'STT_NOTYPE'), ('aaa', 'STT_NOTYPE')], 'aaa'),
            ([('only_label', 'STT_NOTYPE')], 'only_label')]
        for aliases, expected in cases:
            for ordered in (aliases, list(reversed(aliases))):
                with self.subTest(aliases=ordered):
                    build = self.build_symbols([(0x5678, name, kind) for name, kind in ordered])
                    self.assertEqual(build.name(0x5678), expected)

    def test_zero_unknown_and_other_addresses_remain_hex(self):
        build = self.build_symbols([(0, 'null_object', 'STT_OBJECT'),
                                    (0x1234, 'owner', 'STT_OBJECT'),
                                    (0x5678, 'callback', 'STT_FUNC')])
        self.assertEqual(build.name(0), '0x0')
        self.assertEqual(build.name(0x9999), '0x9999')
        self.assertEqual(build.name(0x1234), 'owner')
        self.assertEqual(build.name(0x5678), 'callback')
        for _ in range(100):
            self.assertEqual(build.name(0x1234), 'owner')
            self.assertEqual(build.name(0x5678), 'callback')

    def test_decode_without_elf(self):
        build = decode.Build()
        try:
            event = next(i for i, row in enumerate(build.events) if row[0] == 'MenuCallback_Enter')
            record = next(build.records(decode.RECORD.pack(1, 42, 7, event, 0x107, 0x1234, 1, 9, 0x5678, 0)))
            self.assertEqual(record['event'], 'MenuCallback_Enter')
            self.assertEqual((record['core'], record['task']), (1, 7))
            self.assertEqual(record['callback'], '0x5678')
            self.assertEqual(record['owner'], '0x1234')
            self.assertEqual(build.callbacks[17], ('Query',))
        finally:
            build.close()

    def test_unknown_and_interrupt_are_never_printed_as_a_task(self):
        build = decode.Build()
        try:
            event = next(i for i, row in enumerate(build.events) if row[0] == 'MenuCallback_Enter')
            shown = [next(build.records(decode.RECORD.pack(1, 42, 7, event, context, 0, 0, 0, 0, 0)))['where']
                     for context in (0x000, 0x100, 0x0ff, 0x1ff, 0x001, 0x178, 0x0fe)]
        finally:
            build.close()
        self.assertEqual(shown, ['cpu0/unknown', 'cpu1/unknown', 'cpu0/interrupt', 'cpu1/interrupt',
                                 'cpu0/task1', 'cpu1/task120', 'cpu0/task254'])
        self.assertFalse(any('task0' in text or 'task255' in text for text in shown))

    def test_reject_partial_record(self):
        build = decode.Build()
        try:
            with self.assertRaisesRegex(ValueError, 'Partial log record'):
                list(build.records(bytes(39)))
        finally:
            build.close()


def text_part(sequence, context, value, line, offset, length, text):
    """One Log_Text record as the recorder writes it: 12 text bytes in the last three words."""
    event = next(i for i, row in enumerate(decode.Build().events) if row[0] == 'Log_Text')
    words = struct.unpack('<3I', text.ljust(12, b'\0'))
    return decode.RECORD.pack(sequence, 0, 0, event, context, value,
                              offset | length << 8 | line << 16, *words)


class TextLineTests(unittest.TestCase):
    def lines(self, *raw):
        build = decode.Build()
        lines = decode.TextLines(); out = []
        try:
            for record in build.records(b''.join(raw)):
                out += lines.add(record)
        finally:
            build.close()
        return out + lines.flush()

    def test_short_and_exact_lines_complete(self):
        abc = b'0123456789ab' + b'cdefghijklmnopqrstuvwxyzABCDEFGHIJKL'
        out = self.lines(text_part(1, 0x101, 7, 1, 0, 2, b'ok'),
                         text_part(2, 0x101, 8, 2, 0, 48, abc[:12]),
                         text_part(3, 0x101, 8, 2, 12, 48, abc[12:24]),
                         text_part(4, 0x101, 8, 2, 24, 48, abc[24:36]),
                         text_part(5, 0x101, 8, 2, 36, 48, abc[36:48]))
        self.assertEqual([(l['sequence'], l['value'], l['text'], l['complete']) for l in out],
                         [(1, 7, 'ok', True), (2, 8, abc.decode(), True)])

    def test_text_lines_show_unknown_and_interrupt_writers(self):
        out = self.lines(text_part(1, 0x100, 7, 1, 0, 2, b'ok'), text_part(2, 0x0ff, 8, 2, 0, 2, b'ok'),
                         text_part(3, 0x107, 9, 3, 0, 2, b'ok'))
        shown = [decode.format_text(line) for line in out]
        self.assertIn(' cpu1/unknown Log_Text', shown[0])
        self.assertIn(' cpu0/interrupt Log_Text', shown[1])
        self.assertIn(' cpu1/task7 Log_Text', shown[2])

    def test_empty_line_is_one_complete_part(self):
        out = self.lines(text_part(1, 0x101, 3, 1, 0, 0, b''))
        self.assertEqual([(l['value'], l['text'], l['complete']) for l in out], [(3, '', True)])

    def test_dropped_middle_part_shows_gap_and_never_fills_it(self):
        out = self.lines(text_part(1, 0x101, 10, 1, 0, 30, b'A' * 12),
                         text_part(3, 0x101, 10, 1, 24, 30, b'C' * 6))
        self.assertEqual([(l['sequence'], l['text'], l['complete']) for l in out],
                         [(1, 'A' * 12 + '<missing 12-23>' + 'C' * 6, False)])

    def test_dropped_final_part_is_incomplete(self):
        out = self.lines(text_part(1, 0x101, 4, 1, 0, 48, b'x' * 12),
                         text_part(2, 0x101, 4, 1, 12, 48, b'y' * 12),
                         text_part(3, 0x101, 4, 1, 24, 48, b'z' * 12))
        self.assertEqual([(l['text'], l['complete']) for l in out],
                         [('x' * 12 + 'y' * 12 + 'z' * 12 + '<missing 36-47>', False)])

    def test_writers_interleave_by_context(self):
        out = self.lines(text_part(1, 0x101, 1, 1, 0, 24, b'a' * 12),
                         text_part(2, 0x202, 2, 2, 0, 24, b'b' * 12),
                         text_part(3, 0x101, 1, 1, 12, 24, b'a' * 12),
                         text_part(4, 0x202, 2, 2, 12, 24, b'b' * 12))
        self.assertEqual([(l['sequence'], l['text'], l['complete']) for l in out],
                         [(1, 'a' * 24, True), (2, 'b' * 24, True)])

    def test_identical_value_and_length_never_merge_across_lines(self):
        # Line 1 loses its middle part; line 2 loses its first part. Their tags keep them apart.
        out = self.lines(text_part(1, 0x101, 1, 1, 0, 36, b'A' * 12),
                         text_part(2, 0x101, 1, 1, 24, 36, b'C' * 12),
                         text_part(3, 0x101, 1, 3, 12, 36, b'B' * 12),
                         text_part(4, 0x101, 1, 3, 24, 36, b'D' * 12))
        self.assertEqual([(l['sequence'], l['text'], l['complete']) for l in out],
                         [(1, 'A' * 12 + '<missing 12-23>' + 'C' * 12, False),
                          (3, '<missing 0-11>' + 'B' * 12 + 'D' * 12, False)])

    def test_invalid_part_offsets_are_rejected(self):
        with self.assertRaisesRegex(ValueError, 'Invalid text part'):
            self.lines(text_part(1, 0x101, 1, 1, 5, 24, b'x'))
        with self.assertRaisesRegex(ValueError, 'Invalid text part'):
            self.lines(text_part(1, 0x101, 1, 1, 0, 49, b'x'))
