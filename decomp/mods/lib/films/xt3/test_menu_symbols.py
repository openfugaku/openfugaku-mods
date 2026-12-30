"""The menu-walk and shown-value symbols of targets/xt3-511.json against the xt3-511 image.

menu_table_boot_row_read is the first-row load of the live boot walk; the two *_shown_return
symbols are the return addresses of the menu_shown_value calls in the menu-row-info routine and
the list cursor setup (lib/menu-stock-choices/stock_rows.c). Each is checked by the words around
it, the same words the X-T20 twins have."""
import json
from pathlib import Path
import struct
import unittest

from decomp.mods.lib.films.xt3 import curve_registry as registry

TARGET = Path(__file__).resolve().parents[3] / 'targets/xt3-511.json'


def branch_target(address, word):
    """Target of a BL word (cond 'always') at address."""
    offset = word & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return address + 8 + offset * 4


class MenuSymbols(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.symbols = {name: int(value, 16) for name, value in json.loads(TARGET.read_text())['symbols'].items()}
        try:
            read = registry.firmware_reader()
            read(cls.symbols['menu_table_boot_walk'], 4)
        except Exception as error:
            raise unittest.SkipTest(str(error))
        cls.word = staticmethod(lambda address: struct.unpack('<I', read(address, 4))[0])

    def test_boot_row_read_is_the_first_row_load_after_the_rows_pointer(self):
        load = self.symbols['menu_table_boot_row_read']
        self.assertEqual(self.word(load - 8), 0xe5903014)    # ldr r3,[r0,#0x14]
        self.assertEqual(self.word(load - 4), 0xe3530000)    # cmp r3,#0
        self.assertEqual(self.word(load), 0x15932000)        # ldrne r2,[r3]

    def test_boot_row_read_lies_in_the_walk_that_calls_menu_table_by_key(self):
        walk, load = self.symbols['menu_table_boot_walk'], self.symbols['menu_table_boot_row_read']
        self.assertEqual(self.word(walk), 0xe92d4bf0)        # stmdb sp!,{r4-r9,r11,lr}
        self.assertLess(walk, load)
        calls = [a for a in range(walk, load, 4)
                 if self.word(a) >> 24 == 0xeb and branch_target(a, self.word(a)) == self.symbols['menu_table_by_key']]
        self.assertEqual(len(calls), 1)

    def test_boot_walk_callers(self):
        walk = self.symbols['menu_table_boot_walk']
        for caller in (0x1019420, 0x1d217a0, 0x1d372e4, 0x1d38814, 0x1d38f0c):
            with self.subTest(caller=hex(caller)):
                self.assertEqual(self.word(caller) >> 24, 0xeb)
                self.assertEqual(branch_target(caller, self.word(caller)), walk)

    def test_shown_returns_follow_a_menu_shown_value_call(self):
        for name, next_word in (('menu_row_info_shown_return', 0xe5840008),       # str r0,[r4,#8]
                                ('menu_list_cursor_shown_return', 0xe1a05000)):   # cpy r5,r0
            with self.subTest(name=name):
                address = self.symbols[name]
                call = self.word(address - 4)
                self.assertEqual(call >> 24, 0xeb)
                self.assertEqual(branch_target(address - 4, call), self.symbols['menu_shown_value'])
                self.assertEqual(self.word(address), next_word)


    def test_live_params_sync_is_entered_with_a_snapshot_and_a_notify_flag(self):
        sync = self.symbols['live_params_sync']
        self.assertEqual(self.word(sync), 0xe92d4830)        # push {r4,r5,fp,lr}
        self.assertEqual(self.word(sync + 0x10) >> 24, 0xeb)
        self.assertEqual(self.word(sync + 8), 0xe1a04000)    # mov r4,r0
        self.assertEqual(self.word(sync + 12), 0xe1a05001)   # mov r5,r1

    def test_film_cache_is_the_byte_the_film_updater_compares_and_stores(self):
        cache = self.symbols['live_params_film_cache']
        self.assertEqual(cache, 0x2e145dc + 0x88)
        updater = 0x1f3d594
        self.assertEqual(self.word(updater), 0xe5d02088)     # ldrb r2,[r0,#0x88]
        self.assertEqual(self.word(updater + 0x20), 0xe5c32088)   # strb r2,[r3,#0x88]


if __name__ == '__main__':
    unittest.main()
