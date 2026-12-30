"""The XT1 stock-preview adapter uses its checked cursor and node fields."""
import ctypes
import json
import os
from pathlib import Path
import shutil
import unittest

ROOT = Path(__file__).resolve().parents[5]
LIB = ROOT / 'decomp/mods/lib/resources/settings-preview-xt1'
WORD = ROOT / 'decomp/mods/lib/word-access'

from tools import firmware_registry
from tools.ctest.ninja import HostBuilder, HostLink, HostObject
from decomp.tools import mod as mod_builder


HOST_LIBRARY = HostLink("xt1-stock-preview", (
    HostObject(LIB / "preview.c", ("-std=c11", "-Wall", "-Wextra", "-Werror", "-fPIC"),
               (LIB / "include", WORD / "include"), optional_warnings=False),
    HostObject(WORD / "word_access.c", ("-std=c11", "-Wall", "-Wextra", "-Werror", "-fPIC",
                                          "-DXT1_STOCK_PREVIEW_TEST"),
               (WORD / "include",), optional_warnings=False),
))


class Xt1StockPreviewTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        compiler = os.environ.get('CC') or shutil.which('cc')
        if not compiler:
            raise unittest.SkipTest('C compiler unavailable for the XT1 preview test')
        library = HostBuilder(ROOT, cc=compiler).build_library(HOST_LIBRARY)
        cls.library = ctypes.CDLL(str(library))

        cls.ReadCallback = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p,
            ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32)
        cls.library.xt1_stock_preview_classify.argtypes = [
            cls.ReadCallback, ctypes.c_void_p, ctypes.c_uint32]
        cls.library.xt1_stock_preview_classify.restype = ctypes.c_int

    def test_target_contract_and_ordinary_q_selection_and_missing_refusal(self):
        target = json.loads((ROOT / 'decomp/mods/targets/xt1-552.json').read_text())
        x70_target = json.loads((ROOT / 'decomp/mods/targets/x70-110.json').read_text())
        library = mod_builder.load_lib('resources/settings-preview-xt1')
        self.assertNotIn('targets', library['meta'])
        self.assertEqual(mod_builder.target_incompatibilities(library, target), [])
        self.assertEqual(mod_builder.target_incompatibilities(library, x70_target), [])
        entry = firmware_registry.load('xt1-552')
        self.assertEqual(target['firmware_sha256'], entry['source']['sha256'])

        cursor_node = 0x00c17980
        cursor_selection = 0x00c17988
        cursor_active = 0x00c18cdc
        q_root = 0x00a22358
        q_child_table = 0x00a02788
        setting_id = 0x234

        def word(value):
            return int(value).to_bytes(4, 'little')

        def descriptor(menu_id, node_setting, child_array=0, rows_per_page=0):
            fields = [menu_id, 0, node_setting, rows_per_page, 0, 0, 0, 0,
                      child_array, 0, 0]
            return b''.join(word(field) for field in fields)

        def classify(regions, setting=setting_id):
            calls = []

            def read(_context, address, destination, size):
                calls.append((address, size))
                for base, data in regions.items():
                    offset = address - base
                    if offset >= 0 and offset + size <= len(data):
                        ctypes.memmove(destination, data[offset:offset + size], size)
                        return 1
                return 0

            callback = self.ReadCallback(read)
            result = self.library.xt1_stock_preview_classify(callback, None, setting)
            return result, calls

        cursor = {
            cursor_active: word(1),
            cursor_node: word(0x1000),
            0x1000: descriptor(0x31, setting_id),
        }
        result, calls = classify(cursor)
        self.assertEqual(result, 1)  # ordinary active node whose setting matches
        self.assertIn((cursor_active, 4), calls)
        self.assertIn((cursor_node, 4), calls)
        self.assertIn((0x1000, 44), calls)

        q_rows = [(0x100 + index, 0x5000) for index in range(16)]
        q_rows[1] = (7, 0x4000)
        q_children = b''.join(word(key) + word(child) for key, child in q_rows)
        q_children += word(0x7ffffffe) + word(0)
        q_cursor = {
            cursor_active: word(1),
            cursor_node: word(q_root),
            cursor_selection: word(1),
            q_root: descriptor(0xa2, 5, q_child_table, 16),
            q_child_table: q_children,
            0x4000: descriptor(0x17, setting_id),
        }
        result, calls = classify(q_cursor)
        self.assertEqual(result, 2)  # selected child of root A2
        self.assertIn((q_root, 44), calls)
        self.assertIn((q_child_table + 8, 4), calls)
        self.assertIn((q_child_table + 12, 4), calls)
        self.assertIn((0x4000, 44), calls)
        self.assertEqual(classify(q_cursor, setting_id + 1)[0], 0)
        self.assertEqual(classify({**q_cursor, cursor_active: word(0)})[0], 0)

        catalog_root = dict(q_cursor)
        catalog_root[cursor_node] = word(0x00a079d8)
        catalog_root[0x00a079d8] = descriptor(0xa2, 5, 0x00a2476c, 16)
        self.assertEqual(classify(catalog_root)[0], 0)

        out_of_range = dict(q_cursor)
        out_of_range[cursor_selection] = word(16)
        result, calls = classify(out_of_range)
        self.assertEqual(result, 0)
        self.assertNotIn((q_child_table + 16 * 8, 4), calls)

        wrong_table = dict(q_cursor)
        wrong_table[q_root] = descriptor(0xa2, 5, 0x3000)
        self.assertEqual(classify(wrong_table)[0], 0)

        missing_child = dict(q_cursor)
        del missing_child[0x4000]
        self.assertEqual(classify(missing_child)[0], 0)


if __name__ == '__main__':
    unittest.main(verbosity=2)
