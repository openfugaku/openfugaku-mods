"""Native conversion rows follow each body's located code table, not an X70 row order or width."""
import struct
import unittest

from decomp.mods.lib.films.stock_inputs import (CONVERSION_LAYOUTS, availability_rows, code_table, extended_conversion,
                                                native_conversion_rows, selected_stock, StockInputError)

TERMINATOR = 0xffff
END = 0x7ffffffe
FIRST, ADDED, CARDS = 14, list(range(14, 24)), list(range(200, 216))


def table(rows, words=4):
    """Code rows plus the 0xffff terminator row the lookup scans for."""
    return b''.join(struct.pack(f'<{words}I', *row) for row in rows) + struct.pack(f'<{words}I', *[TERMINATOR]*words)


class ConversionLayouts(unittest.TestCase):
    def test_unlisted_body_names_every_native_film_once_in_each_code_column(self):
        rows = [[i, i, i, END] for i in range(14)]
        self.assertEqual(native_conversion_rows('xe2s-111', table(rows), 14, 4), rows)
        rows[8][2] = 4
        with self.assertRaisesRegex(ValueError, 'Native conversion layout changed'):
            native_conversion_rows('xe2s-111', table(rows), 14, 4)

    def test_listed_body_keeps_its_recorded_columns(self):
        stock = selected_stock('xt1-552')
        data, count, words = code_table(stock, 'ui_film_conversion_slot')
        rows = native_conversion_rows('xt1-552', data, count, words)
        layout = CONVERSION_LAYOUTS['xt1-552']
        self.assertEqual([[row[0], row[2]] for row in rows], layout['rows'])

    def test_listed_body_refuses_changed_bytes(self):
        stock = selected_stock('xt1-552')
        data, count, words = code_table(stock, 'ui_film_conversion_slot')
        data = bytearray(data)
        data[0x40:0x50], data[0x80:0x90] = data[0x80:0x90], data[0x40:0x50]
        with self.assertRaisesRegex(ValueError, 'Native conversion layout changed'):
            native_conversion_rows('xt1-552', bytes(data), count, words)

    def test_terminator_row_is_required(self):
        rows = [[i, i, i, END] for i in range(14)]
        data = bytearray(table(rows))
        data[-16:-12] = struct.pack('<I', TERMINATOR - 1)
        with self.assertRaisesRegex(ValueError, 'Native conversion layout changed'):
            native_conversion_rows('xe2s-111', bytes(data), 14, 4)

    def test_x20_reads_thirteen_three_word_rows(self):
        stock = selected_stock('x20-103')
        data, count, words = code_table(stock, 'ui_film_conversion_slot')
        self.assertEqual((count, words, len(data)), (13, 3, 14*12))
        rows = native_conversion_rows('x20-103', data, count, words)
        self.assertEqual(sorted(row[0] for row in rows), list(range(13)))
        self.assertEqual({row[1] for row in rows}, {END})
        for n in range(3):
            with self.subTest(bracket=n):
                bracket, *shape = code_table(stock, f'ui_film_bracket_{n}_conversion_slot')
                self.assertEqual((bracket, shape), (data, [13, 3]))


class ExtendedConversion(unittest.TestCase):
    def test_x70_rows_continue_the_native_secondary_code(self):
        stock = selected_stock('x70-110')
        data, count, words = code_table(stock, 'ui_film_conversion_slot')
        rows = native_conversion_rows('x70-110', data, count, words)
        self.assertEqual(extended_conversion(rows, words, FIRST, ADDED, CARDS),
                         rows + [[v, v-3, v, END] for v in ADDED] + [[u, u-3, u, END] for u in CARDS]
                         + [[TERMINATOR]*4])

    def test_x70_bracket_rows_leave_the_unused_codes_unset(self):
        stock = selected_stock('x70-110')
        data, count, words = code_table(stock, 'ui_film_bracket_0_conversion_slot')
        rows = native_conversion_rows('x70-110', data, count, words)
        self.assertEqual(extended_conversion(rows, words, FIRST, ADDED, CARDS),
                         rows + [[v, END, v, END] for v in ADDED + CARDS] + [[TERMINATOR]*4])

    def test_x20_keeps_every_added_film_at_the_row_its_id_names(self):
        stock = selected_stock('x20-103')
        data, count, words = code_table(stock, 'ui_film_conversion_slot')
        rows = native_conversion_rows('x20-103', data, count, words)
        emitted = extended_conversion(rows, words, FIRST, ADDED, CARDS)
        self.assertEqual(emitted[:13], rows)
        self.assertEqual(emitted[13], [END]*3)
        self.assertEqual([emitted[v] for v in ADDED], [[v, END, v] for v in ADDED])
        self.assertEqual(emitted[FIRST+len(ADDED):-1], [[u, END, u] for u in CARDS])
        self.assertEqual(emitted[-1], [TERMINATOR]*3)

    def test_more_native_films_than_the_first_added_id_refuses(self):
        rows = [[i, END, i] for i in range(15)]
        with self.assertRaisesRegex(StockInputError, '15 native films'):
            extended_conversion(rows, 3, FIRST, ADDED, CARDS)


class Availability(unittest.TestCase):
    def test_value_rows_follow_the_located_row_count_and_stride(self):
        for firmware, stride, counts, template in (('x70-110', 0x60, (13, 13, 13, 13), 13),
                                                   ('x30-103', 0x6c, (13, 13, 13, 13), 13),
                                                   ('x20-103', 0x6c, (14, 11, 11, 11), 12)):
            stock = selected_stock(firmware)
            for n, count in enumerate(counts):
                with self.subTest(firmware=firmware, table=n):
                    rows, flags = availability_rows(stock, f'ui_film_availability_{n}')
                    self.assertEqual((len(rows), {4*len(row) for row in rows}), (count, {stride}))
                    self.assertEqual(rows[-1][0], END)
                    self.assertEqual(flags, next(row[1:] for row in rows if row[0] == template))

    def test_value_column_holds_film_codes_not_picker_values(self):
        # The X20 brackets list its ten films in X70 numbering: MONOCHROME 7, where its pickers list 11.
        rows, _ = availability_rows(selected_stock('x20-103'), 'ui_film_availability_1')
        self.assertEqual([row[0] for row in rows[:-1]], [0, 3, 1, 11, 12, 7, 9, 8, 10, 5])


if __name__ == '__main__':
    unittest.main()
