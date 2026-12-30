"""XT1 ordinary-choice records use five words with the label in word 1."""
import ctypes
import json
import os
from pathlib import Path
import shutil
import unittest

ROOT = Path(__file__).resolve().parents[5]
LIB = ROOT / 'decomp/mods/lib/resources/choice-records-xt1'
WORD = ROOT / 'decomp/mods/lib/word-access'

from tools.ctest.ninja import HostBuilder, HostLink, HostObject
from decomp.tools import mod as mod_builder


HOST_LIBRARY = HostLink("xt1-choice-records", (
    HostObject(LIB / "choice_records.c", ("-std=c11", "-Wall", "-Wextra", "-Werror", "-fPIC"),
               (LIB / "include", WORD / "include"), optional_warnings=False),
    HostObject(WORD / "word_access.c", ("-std=c11", "-Wall", "-Wextra", "-Werror", "-fPIC",
                                          "-DXT1_CHOICE_RECORDS_TEST"),
               (WORD / "include",), optional_warnings=False),
))


class Xt1ChoiceRecordTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        compiler = os.environ.get('CC') or shutil.which('cc')
        if not compiler:
            raise unittest.SkipTest('C compiler unavailable for the XT1 record test')
        library = HostBuilder(ROOT, cc=compiler).build_library(HOST_LIBRARY)
        cls.library = ctypes.CDLL(str(library))
        cls.library.xt1_choice_records_write.argtypes = [
            ctypes.c_void_p, ctypes.c_size_t,
            ctypes.POINTER(ctypes.c_uint32), ctypes.c_size_t]
        cls.library.xt1_choice_records_write.restype = ctypes.c_int

    def test_explicit_arm32_library_contract(self):
        library = mod_builder.load_lib('resources/choice-records-xt1')
        xt1 = json.loads((ROOT / 'decomp/mods/targets/xt1-552.json').read_text())
        self.assertEqual(library['meta']['architectures'], ['arm32'])
        self.assertEqual(mod_builder.target_incompatibilities(library, xt1), [])
        rows = mod_builder.load_lib('resources/settings-rows-xt1')
        self.assertIn('resources/choice-records-xt1', rows['libs'])

    def test_adjacent_rows_put_only_label_resources_in_word_one(self):
        labels = (ctypes.c_uint32 * 3)(0x0000050f, 0xff00010a, 0x12345678)
        record_bytes = 20
        capacity = record_bytes * len(labels)
        storage = (ctypes.c_ubyte * (capacity + 8))()
        for index in range(len(storage)):
            storage[index] = 0xa5
        destination = ctypes.byref(storage, 4)

        self.assertEqual(self.library.xt1_choice_records_write(
            destination, capacity, labels, len(labels)), 1)

        expected = b''.join(
            b'\0' * 4 + int(label).to_bytes(4, 'little') + b'\0' * 12
            for label in labels)
        actual = bytes(storage[4:4 + capacity])
        self.assertEqual(len(actual), 3 * 20)
        self.assertEqual(actual, expected)
        self.assertEqual(bytes(storage[:4]), b'\xa5' * 4)
        self.assertEqual(bytes(storage[4 + capacity:]), b'\xa5' * 4)

    def test_short_buffer_and_invalid_inputs_do_not_write_partial_rows(self):
        labels = (ctypes.c_uint32 * 2)(0x111, 0x222)
        storage = (ctypes.c_ubyte * 40)(*([0xa5] * 40))
        before = bytes(storage)

        self.assertEqual(self.library.xt1_choice_records_write(
            storage, 39, labels, 2), 0)
        self.assertEqual(bytes(storage), before)
        self.assertEqual(self.library.xt1_choice_records_write(
            storage, 40, None, 2), 0)
        self.assertEqual(bytes(storage), before)
        self.assertEqual(self.library.xt1_choice_records_write(
            None, 40, labels, 2), 0)

        overflowing_count = ctypes.c_size_t(-1).value // 20 + 1
        self.assertEqual(self.library.xt1_choice_records_write(
            storage, 40, labels, overflowing_count), 0)
        self.assertEqual(bytes(storage), before)
        self.assertEqual(self.library.xt1_choice_records_write(
            None, 0, None, 0), 1)


if __name__ == '__main__':
    unittest.main(verbosity=2)
