"""Parent-value generation leaves every native picker field intact."""
import importlib.util
from pathlib import Path
import unittest

SOURCE = Path(__file__).resolve().parents[2] / 'lib/films/generate.py'
spec = importlib.util.spec_from_file_location('menu_icon_generator', SOURCE)
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class ParentIconRecords(unittest.TestCase):
    def test_stock_and_added_rows_keep_picker_names_and_descriptions(self):
        rows = [[100 * row + word for word in range(8)] for row in range(17)]
        before = [row[:] for row in rows]
        icons = [0xff000426 + row for row in range(17)]
        generator.parent_icon_records(rows, icons)
        for row, original, icon in zip(rows, before, icons):
            self.assertEqual(row, [icon, *original[1:]])

    def test_refuses_missing_or_text_artwork(self):
        # Row width is the body's picker record size, so only the count and artwork kind are checked.
        for rows, icons in (([[0] * 8], []), ([[0] * 8], [0xe00])):
            with self.assertRaises(ValueError):
                generator.parent_icon_records(rows, icons)


if __name__ == '__main__':
    unittest.main()
