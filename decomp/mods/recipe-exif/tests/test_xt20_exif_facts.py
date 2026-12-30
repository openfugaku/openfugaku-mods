"""The X-T20 2.11 facts lib/picture-metadata/xpp rests on, read from stock's own bytes."""
from functools import cache
import json
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[4]
TARGET = ROOT / 'decomp/mods/targets/xt20-211.json'
EXIF_TABLE, ROW_BYTES, USER_COMMENT_ROW = 0xec92c0, 32, 20
TABLE_SELECT, IFD_WRITE = 0xc314e8, 0xc24b60


@cache
def stocks():
    from decomp.tools import mod_port
    return mod_port.load_target('xt20-211')[1]


def words(address, count=1):
    for stock in stocks():
        if stock['base'] <= address and address + 4 * count <= stock['base'] + len(stock['data']):
            return struct.unpack_from(f'<{count}I', stock['data'], address - stock['base'])
    raise AssertionError(f'{address:#x} is outside every stock unit')


def movw_movt(address):
    low, high = words(address, 2)
    assert low & 0x0ff00000 == 0x03000000 and high & 0x0ff00000 == 0x03400000, (hex(low), hex(high))
    imm = lambda word: ((word >> 4) & 0xf000) | (word & 0xfff)
    return imm(high) << 16 | imm(low)


class XT20RecipeExifFacts(unittest.TestCase):
    def test_the_writer_passes_kind_1_to_both_writers(self):
        symbols = json.loads(TARGET.read_text())['symbols']
        self.assertEqual(int(symbols['exif_ifd_write'], 0), IFD_WRITE)
        self.assertEqual(words(IFD_WRITE)[0], 0xe92d4830)       # push {r4, r5, fp, lr}
        self.assertEqual(words(0xc24bdc)[0], 0xe3a00001)        # mov r0, #1 for 0xc31c10
        self.assertEqual((words(0xc24c0c)[0], words(0xc24c28)[0]), (0xe3a02001,) * 2)   # mov r2, #1 for 0xc3162c

    def test_kind_1_selects_the_exif_ifd_table(self):
        case = words(TABLE_SELECT + 0x14 + 4 * 1)[0]
        self.assertEqual(movw_movt(case), EXIF_TABLE)

    def test_the_user_comment_row_is_the_x100fs(self):
        row = words(EXIF_TABLE + ROW_BYTES * USER_COMMENT_ROW, 8)
        # tag 0x9286 UserComment, type 7 UNDEFINED, no callback, count 256, value offset 0x184 from src.
        self.assertEqual(row, (0x00039286, 0x01000007, 0, 256, 0, 3, 0, 0x184))


if __name__ == '__main__':
    unittest.main()
