"""Ordered key filters retain paired release delivery across consumers."""
from elftools.elf.elffile import ELFFile
from pathlib import Path
import unittest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture


class KeyFilterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.runtime(LIB / "tests/key-filter-probe")
        with (cls.build / "mods.elf").open("rb") as stream:
            cls.symbols = {
                symbol.name: symbol["st_value"]
                for symbol in ELFFile(stream).get_section_by_name(".symtab").iter_symbols()
            }

    def setUp(self):
        self.fixture = NativeFixture(self.build, max_instructions=100_000)
        initial_count = self.word("key_filter_count")
        self.assertEqual(self.call("probe_filter_install"), 0)
        self.assertEqual(self.word("key_filter_count"), initial_count + 2)
        self.assertEqual(self.call("probe_filter_install"), 0)
        self.assertEqual(self.word("key_filter_count"), initial_count + 2)

    def call(self, name, *args):
        return self.fixture.call(self.symbols[name], args, max_instructions=100_000)

    def word(self, name):
        return self.fixture.get(self.symbols[name])

    def test_release_reaches_press_filters_after_newest_filter_consumes_it(self):
        dispatch = self.symbols["FM_Input_keyFilterDispatch"]
        self.assertEqual(self.call("FM_Input_keyFilterDispatch", 5, 0, 0), 1)
        self.assertEqual(self.word("probe_filter_held"), 1)

        # One-shot stock notifications have no matching release and must not
        # consume the bounded table of active key lifetimes.
        for code in range(0x300, 0x320):
            self.assertEqual(self.fixture.call(dispatch, (code, 0, 0)), 0)

        self.assertEqual(self.fixture.call(dispatch, (5, 17, 0x40)), 1)
        self.assertEqual(self.fixture.call(dispatch, (5, 29, 0x80)), 1)
        self.assertEqual(self.word("probe_filter_held"), 0)
        self.assertEqual(self.word("probe_filter_order_count"), 6)
        self.assertEqual(
            [self.fixture.get(self.symbols["probe_filter_order"] + index * 4)
             for index in range(6)],
            [0x10000, 0x20000, 0x10040, 0x20040, 0x10080, 0x20080],
        )

    def test_observer_sees_final_result_without_changing_consumption_or_pairing(self):
        self.call('probe_filter_observe', 1)
        for count, (code, operation, phase, consumed, held) in enumerate(
            [(5, 17, 0, 1, 1), (6, 23, 0, 0, 1),
             (5, 29, 0x40, 1, 1), (5, 31, 0x80, 1, 0),
             (0x816, 41, 0, 0, 0)], 1):
            self.assertEqual(self.call('FM_Input_keyFilterDispatch', code, operation, phase), consumed)
            self.assertEqual([self.fixture.get(self.symbols['probe_filter_result'] + i * 4)
                              for i in range(6)], [code, operation, phase, consumed, held, count])
        self.call('probe_filter_observe', 0)
        self.assertEqual(self.call('FM_Input_keyFilterDispatch', 5, 0, 0), 1)
        self.assertEqual(self.fixture.get(self.symbols['probe_filter_result'] + 20), 5)

    def test_permanent_observer_is_deduplicated_and_sees_consumed_entry_and_release(self):
        self.assertEqual(self.call('probe_filter_subscribe'), 0)
        self.assertEqual(self.call('probe_filter_subscribe'), 0)
        for sequence, phase in enumerate((0, 0x40, 0x80), 1):
            self.assertEqual(self.call('FM_Input_keyFilterDispatch', 5, 9, phase), 1)
            self.assertEqual([self.fixture.get(self.symbols['probe_filter_result'] + i * 4)
                              for i in range(6)],
                             [5, 9, phase, 1, int(phase != 0x80), sequence])


if __name__ == "__main__":
    unittest.main()
