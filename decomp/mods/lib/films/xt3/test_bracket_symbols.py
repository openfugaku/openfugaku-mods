"""Static byte checks for X-T3 5.11 FILM SIMULATION BKT symbols and tables.

Build-free: reads FWUP0019.DAT through curve_registry.firmware_reader('xt3-511')
and checks every address, table header, stock row key, conversion row, avail
record, and instruction site that lib/films/xt20-brackets/brackets.c and
targets/xt3-511.h rely on.
"""
import json
from pathlib import Path
import re
import struct
import unittest

from decomp.mods.lib.films.xt3 import curve_registry as registry

MODS = Path(__file__).resolve().parents[3]
TARGET = MODS / 'targets/xt3-511.json'
TARGET_HEADER = MODS / 'targets/xt3-511.h'

EXPECTED_STOCK_KEYS = [0, 3, 1, 0xe, 0xd, 0xc, 0xf, 0x11, 0x13, 0x12, 0x14, 8, 0xa, 9, 0xb, 5]
ROW_END = 0x7ffffffe
TABLE_PARENT_OFFSET = 0x10
TABLE_ROWS_OFFSET = 0x14
TABLE_RESOURCES_OFFSET = 0x18
TABLE_PROPERTY_OFFSET = 0x04
CONV_TERMINATOR = (0xffff, 0xffff, 0xffff, 0xffff)


def branch_target(address, word):
    """Target of an unconditional A32 B/BL word at address."""
    offset = word & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return address + 8 + offset * 4


class BracketSymbols(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.target = json.loads(TARGET.read_text())
        cls.symbols = {name: int(value, 16) for name, value in cls.target['symbols'].items()}
        try:
            read = registry.firmware_reader('xt3-511')
            read(cls.symbols['film_bracket_conv_table'], 16)
        except Exception as error:
            raise unittest.SkipTest(str(error))
        cls.read = staticmethod(read)
        cls.word = staticmethod(lambda address: struct.unpack('<I', read(address, 4))[0])

    def test_conversion_table_and_props(self):
        conv_base = self.symbols['setp_conv_tables']
        conv_table = self.symbols['film_bracket_conv_table']
        for prop in range(0x304, 0x30a):
            with self.subTest(prop=hex(prop)):
                self.assertEqual(self.word(conv_base + 4 * prop), conv_table)

        rows = []
        for idx in range(25):
            row = struct.unpack('<4I', self.read(conv_table + idx * 16, 16))
            if row == CONV_TERMINATOR:
                break
            rows.append(row)
        self.assertEqual(len(rows), 21)
        self.assertEqual(rows[0], (0x0, ROW_END, 0x0, 0x1))
        self.assertEqual(rows[15], (0x12, ROW_END, 0x12, ROW_END))

    def test_avail_records_linked_for_bracket_props(self):
        avail_list = self.symbols['setp_avail_list']
        expected = {
            (116, 0x304): self.symbols['film_bracket1_avail_record'],
            (117, 0x305): self.symbols['film_bracket2_avail_record'],
            (118, 0x306): self.symbols['film_bracket3_avail_record'],
        }
        for (idx, prop), rec in expected.items():
            with self.subTest(idx=idx, prop=hex(prop)):
                got_prop, kind, _pad, got_rec = struct.unpack('<HBBI', self.read(avail_list + idx * 8, 8))
                self.assertEqual(got_prop, prop)
                self.assertEqual(kind, 0)
                self.assertEqual(got_rec, rec)

    def test_bracket_menu_tables_rows_and_resources(self):
        parent = 0x0137c338
        self.assertEqual(self.word(parent + TABLE_PROPERTY_OFFSET), 0x302)
        rec_res = self.symbols['recmenu_fsim_resources']
        rec_badge0 = self.word(rec_res + 4)

        for slot in (1, 2, 3):
            with self.subTest(slot=slot):
                tbl = self.symbols[f'bkt_fsim{slot}_table']
                rows_ptr = self.symbols[f'bkt_fsim{slot}_rows']
                res_ptr = self.symbols[f'bkt_fsim{slot}_resources']
                self.assertEqual(self.word(tbl + TABLE_PROPERTY_OFFSET), 0x303 + slot)
                self.assertEqual(self.word(tbl + TABLE_PARENT_OFFSET), parent)
                self.assertEqual(self.word(tbl + TABLE_ROWS_OFFSET), rows_ptr)
                self.assertEqual(self.word(tbl + TABLE_RESOURCES_OFFSET), res_ptr)

                keys = []
                for idx in range(len(EXPECTED_STOCK_KEYS) + 1):
                    key, child = struct.unpack('<2I', self.read(rows_ptr + idx * 8, 8))
                    if key == ROW_END:
                        self.assertEqual(child, 0)
                        break
                    self.assertEqual(child, 0)
                    keys.append(key)
                self.assertEqual(keys, EXPECTED_STOCK_KEYS)
                # Word 1 is the badge icon ID (matches PROVIA's recmenu badge); word 2 is the label ID.
                self.assertEqual(self.word(res_ptr + 4), rec_badge0)
                self.assertNotEqual(self.word(res_ptr + 8), 0)

    def test_restated_bkt_rows_match_firmware(self):
        text = TARGET_HEADER.read_text()
        match = re.search(r'#define\s+XPP_FILM_BRACKET_ROWS\s*\{(.*?)XPP_STOCK_ROW_END', text, re.S)
        self.assertIsNotNone(match)
        keys = [int(k, 0) for k in re.findall(r'\{\s*(0x[0-9a-fA-F]+|\d+)\s*,\s*0\s*\}', match.group(1))]
        self.assertEqual(keys, EXPECTED_STOCK_KEYS)

    def test_profile_build_slot_call_and_metadata_layout(self):
        call = self.symbols['film_still_profile_slot_call']
        build = self.symbols['profile_build']
        slot_fn = self.symbols['film_slot_for_stored']

        self.assertEqual(build, 0x01d87790)
        self.assertEqual(call, 0x01d87860)
        self.assertEqual(self.word(build + 0x0c), 0xe1a04000)   # mov r4, r0 (profile)
        self.assertEqual(self.word(build + 0x10), 0xe1a05001)   # mov r5, r1 (metadata)
        self.assertEqual(self.word(call - 8), 0xe5d51008)       # ldrb r1, [r5, #8]
        self.assertEqual(self.word(call - 4), 0xe2840058)       # add r0, r4, #0x58
        self.assertEqual(self.word(call) >> 24, 0xeb)
        self.assertEqual(branch_target(call, self.word(call)), slot_fn)

    def test_still_profile_prepare_copies_drive_film_and_shot_link(self):
        prepare = 0x01e88000
        self.assertEqual(self.word(prepare + 0x0c), 0xe1a05000)  # mov r5, r0 (shot)
        self.assertEqual(self.word(prepare + 0x14), 0xe1a04002)  # mov r4, r2 (metadata)
        self.assertEqual(self.word(0x01e8804c), 0xe5d5336c)      # ldrb r3, [r5, #0x36c] (drive kind)
        self.assertEqual(self.word(0x01e88050), 0xe5c43002)      # strb r3, [r4, #2]
        self.assertEqual(self.word(0x01e8808c), 0xe5d53384)      # ldrb r3, [r5, #0x384] (stored film)
        self.assertEqual(self.word(0x01e88090), 0xe5c43008)      # strb r3, [r4, #8]
        self.assertEqual(self.word(0x01e880e0), 0xe2853d80 | 0xce)  # add r3, r5, #0x3380
        self.assertEqual(self.word(0x01e880e4), 0xe2833010)      # add r3, r3, #0x10 (shot + 0x3390)
        self.assertEqual(self.word(0x01e880e8), 0xe5843014)      # str r3, [r4, #0x14]
        self.assertEqual(self.word(0x01e88608) >> 24, 0xeb)
        self.assertEqual(branch_target(0x01e88608, self.word(0x01e88608)), self.symbols['profile_build'])

    def test_bracket_frame_producer_ordinal_and_drive_kind(self):
        self.assertEqual(self.word(0x01eb0200), 0xe2853c2d)      # add r3, r5, #0x2d00
        self.assertEqual(self.word(0x01eb0204), 0xe1d392bc)      # ldrh sb, [r3, #0x2c] (shot + 0x2d2c)
        self.assertEqual(self.word(0x01eb04f4), 0xe5d5336c)      # ldrb r3, [r5, #0x36c] (drive kind)
        self.assertEqual(self.word(0x01eb0500), 0xe3530006)      # cmp r3, #6 (FILM SIMULATION BKT)
        self.assertEqual(self.word(0x01eb0504) >> 24, 0x0a)
        self.assertEqual(branch_target(0x01eb0504, self.word(0x01eb0504)), 0x01eb081c)
        self.assertEqual(self.word(0x01eb081c), 0xe0859009)      # add sb, r5, sb
        self.assertEqual(self.word(0x01eb0820), 0xe5d933d7)      # ldrb r3, [sb, #0x3d7]
        self.assertEqual(self.word(0x01eb0824), 0xe5c53384)      # strb r3, [r5, #0x384]

    def test_setp_apply_row_routes_bracket_props_to_setter(self):
        jt_apply = 0x01d4a970
        expected_cases = {0x304: 0x01d4e7e4, 0x305: 0x01d4e80c, 0x306: 0x01d4e834}
        for slot, (prop, case_addr) in enumerate(expected_cases.items()):
            with self.subTest(prop=hex(prop)):
                self.assertEqual(self.word(jt_apply + 4 * (prop - 0x0a)), case_addr)
                # setp_set (0x00f21098), slot index in r1, then 0x0101e630 (calls 0x010339ac).
                self.assertEqual(branch_target(case_addr + 0x0c, self.word(case_addr + 0x0c)), 0x00f21098)
                self.assertEqual(self.word(case_addr + 0x18), 0xe3a01000 | slot)
                self.assertEqual(branch_target(case_addr + 0x20, self.word(case_addr + 0x20)), 0x0101e630)
        self.assertEqual(branch_target(0x0101e644, self.word(0x0101e644)), 0x010339ac)


if __name__ == '__main__':
    unittest.main()
