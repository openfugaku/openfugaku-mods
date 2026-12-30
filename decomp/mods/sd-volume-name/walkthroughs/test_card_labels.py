"""Read named and stock unnamed FAT32 media without accepting blank sectors."""
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from tools.walkthroughs import sd_presentation


class CardLabelTests(unittest.TestCase):
    def labels(self, label, *, signature=b'\x55\xaa'):
        sectors = [bytearray(512) for _ in range(4)]
        sectors[0][0x1c6:0x1ca] = (1).to_bytes(4, 'little')
        boot = sectors[1]
        boot[0x0b:0x0d] = (512).to_bytes(2, 'little')
        boot[0x0d] = boot[0x10] = 1
        boot[0x0e:0x10] = (1).to_bytes(2, 'little')
        boot[0x24:0x28] = (1).to_bytes(4, 'little')
        boot[0x2c:0x30] = (2).to_bytes(4, 'little')
        boot[0x47:0x52] = label
        boot[0x1fe:0x200] = signature
        if label != bytes(11):
            sectors[3][:11] = label
            sectors[3][11] = 0x08
        medium = SimpleNamespace(sector=lambda page: bytes(sectors[page]))
        sd_card = SimpleNamespace(medium=lambda: medium)
        with patch.object(sd_presentation.CardFiles, 'for_board', return_value=sd_card):
            return sd_presentation.card_labels(SimpleNamespace(board=None))

    def test_stock_zeroed_label_is_unnamed(self):
        self.assertEqual(self.labels(bytes(11)), ('', None))

    def test_date_label_is_read_from_both_locations(self):
        self.assertEqual(self.labels(b'2026-10-23 '), ('2026-10-23', '2026-10-23'))

    def test_unformatted_sector_is_refused(self):
        with self.assertRaisesRegex(AssertionError, 'boot signature'):
            self.labels(bytes(11), signature=bytes(2))


if __name__ == '__main__':
    unittest.main()
