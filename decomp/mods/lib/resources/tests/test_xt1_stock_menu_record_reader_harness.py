"""Check XT1 shooting-menu records through the stock ARM accessor."""
import struct
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[5]

from emulator.boards.boot_profile import resolve_boot
from tools.emulator.prepare.harness import FirmwareHarness


RECORD_WORD_GETTER = 0x00f06c70
ROOT_TABLE = 0x00ae8444
SHOOTING_ROOT_INDEX = 1
SHOOTING_ROOT = 0x00a22afc
SHOOTING_SETTING = 5
CHILDREN = 0x00a19724
RECORDS = 0x00a22fd4
STOCK_ROWS = 34
CHILD_BYTES = 8
RECORD_BYTES = 20
SENTINEL = 0x7ffffffe
SHOOTING_KEYS = {0x96: 0, 0x97: 1}


class Xt1StockMenuRecordReaderHarnessTests(unittest.TestCase):
    def setUp(self):
        profile = resolve_boot('xt1-552', overlays=())
        self.harness = FirmwareHarness(
            profile=profile,
            sections=('stream-0016025c', 'stream-0038025c'),
            ram_fixture=(),
        )
        self.addCleanup(self.harness.board.close)

    def _word(self, address):
        return struct.unpack('<I', self.harness.read(address, 4))[0]

    def test_stock_accessor_reads_all_five_words_for_two_shooting_rows(self):
        self.assertEqual(self.harness.read(RECORD_WORD_GETTER, 4),
                         bytes.fromhex('f04f2de9'))
        self.assertEqual(self._word(ROOT_TABLE + 4 * SHOOTING_ROOT_INDEX),
                         SHOOTING_ROOT)

        descriptor = struct.unpack('<11I', self.harness.read(SHOOTING_ROOT, 44))
        self.assertEqual((descriptor[0], descriptor[2], descriptor[3]),
                         (SHOOTING_ROOT_INDEX, SHOOTING_SETTING, 7))
        self.assertEqual((descriptor[8], descriptor[9]), (CHILDREN, RECORDS))

        row_index = 0
        while row_index <= STOCK_ROWS:
            key, child = struct.unpack(
                '<2I', self.harness.read(CHILDREN + row_index * CHILD_BYTES, CHILD_BYTES))
            if (key, child) == (SENTINEL, 0):
                break
            self.assertNotEqual(key, SENTINEL)
            row_index += 1
        self.assertEqual(row_index, STOCK_ROWS)

        for key, expected_row in SHOOTING_KEYS.items():
            with self.subTest(key=hex(key)):
                row_key, child = struct.unpack(
                    '<2I', self.harness.read(CHILDREN + expected_row * CHILD_BYTES,
                                             CHILD_BYTES))
                self.assertEqual(row_key, key)
                self.assertNotEqual(child, 0)
                record = self.harness.read(RECORDS + expected_row * RECORD_BYTES,
                                           RECORD_BYTES)
                expected_words = struct.unpack('<5I', record)
                for word_index, expected in enumerate(expected_words):
                    with self.subTest(word_index=word_index):
                        result = self.harness.call(
                            RECORD_WORD_GETTER,
                            (SHOOTING_ROOT_INDEX, SHOOTING_SETTING, key, word_index),
                            max_instructions=10000,
                        )
                        self.assertTrue(result['returned'], result)
                        self.assertIsNone(result['failure'], result)
                        self.assertEqual(result['return_value'], expected)

        terminal_key, terminal_child = struct.unpack(
            '<2I', self.harness.read(CHILDREN + STOCK_ROWS * CHILD_BYTES, CHILD_BYTES))
        self.assertEqual((terminal_key, terminal_child), (SENTINEL, 0))


if __name__ == '__main__':
    unittest.main(verbosity=2)
