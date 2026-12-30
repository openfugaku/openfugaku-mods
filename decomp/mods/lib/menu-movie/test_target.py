"""The MOVIE SET-UP binding keeps each body's stock rows: X70 four, X30 five.
X30 lib rows lend key 1 (listed by both stock ascent gates, no stock row)."""
import importlib.util
from pathlib import Path
import unittest

HERE = Path(__file__).resolve().parent


def _load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


generator = _load('menu_movie_generate', HERE / 'menu_movie.py')
gates = _load('menu_movie_key_gates_generate', HERE / 'key-gates' / 'key_gates.py')


class MenuMovieTargetTests(unittest.TestCase):
    def test_stock_rows_per_body(self):
        for fid, rows in (('x70-110', 4), ('x30-103', 5)):
            with self.subTest(firmware=fid):
                self.assertEqual(generator.contract(generator.StockInputs(fid)), dict(STOCK_ROWS=rows))

    def test_x30_lent_key(self):
        # BACK (state 0x11 action 0x0101ba6c) and LEFT (0x01015c10) of UI machine 75 list
        # {0,1,3,5,4,6,7}; stock rows use 0,3,4,6,7; other MOVIE SET-UP tests name only 6.
        self.assertEqual(gates.contract(gates.StockInputs('x30-103')), dict(KEY=1))


if __name__ == '__main__':
    unittest.main()
