"""Recipe film names, compiled on the host: earlier names load, export stays canonical."""
import ctypes
from pathlib import Path
import unittest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

HERE = Path(__file__).resolve().parents[1]
ROOT = HERE.parents[3]


class IdentityTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        flags = ('-std=c11', '-Wall', '-Wextra', '-Werror', '-fPIC')
        obj = HostObject(HERE / 'names.c', flags, (HERE / 'include',), optional_warnings=False)
        library = HostBuilder(ROOT, cc='cc').build_library(HostLink('film-names', (obj,)))
        cls.native = ctypes.CDLL(str(library))
        cls.native.FM_FilmNames_match.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int]
        cls.native.FM_FilmNames_lookup.argtypes = [ctypes.c_char_p]
        cls.native.FM_FilmNames_name.restype = ctypes.c_char_p

    def lookup(self, name):
        return self.native.FM_FilmNames_lookup(name.encode())

    def test_only_names_fold_hyphens(self):
        name, filename = 0, 1
        match = self.native.FM_FilmNames_match
        self.assertTrue(match(b'Classic-Negative', b'classic negative', name))
        self.assertTrue(match(b'213A-B.JSN', b'213a-b.jsn', filename))
        self.assertFalse(match(b'213A-B.JSN', b'213A B.JSN', filename))
        self.assertFalse(match(b'213A.JSN', b'213A.JSNx', filename))

    def test_canonical_order_and_bounds(self):
        ids = (0, 3, 1, 13, 12, 11, 7, 9, 8, 10, 5, *range(14, 25))
        for index, ident in enumerate(ids):
            self.assertEqual(self.native.FM_FilmNames_id(index), ident)
        self.assertEqual(self.native.FM_FilmNames_id(-1), -1)
        self.assertEqual(self.native.FM_FilmNames_id(len(ids)), -1)
        self.assertEqual(self.native.FM_FilmNames_name(24), b'Warm Chrome')

    def test_classic_negative_x70_loads_as_classic_negative(self):
        for name in ('Classic Negative X70', 'classic negative x70', 'CLASSIC-NEGATIVE-X70'):
            with self.subTest(name=name):
                self.assertEqual(self.lookup(name), 15)
        self.assertEqual(self.lookup('Classic Negative'), 15)

    def test_export_writes_only_canonical_names(self):
        self.assertEqual(self.native.FM_FilmNames_name(15), b'Classic Negative')
        self.assertIsNone(self.native.FM_FilmNames_name(25))

    def test_alias_does_not_capture_other_names(self):
        for name in ('Classic Negative X7', 'Classic Negative X70 ', 'X70'):
            with self.subTest(name=name):
                self.assertEqual(self.lookup(name), -1)


if __name__ == '__main__':
    unittest.main()
