"""Build-free static symbol and byte checks for X-T3 5.11 playback RAW conversion.

Verifies the checked tables, call sites, branch targets, and MakerNote rule table
against the registered xt3-511 FWUP0019.DAT image without building any mod."""
from hashlib import sha256
import json
from pathlib import Path
import struct
import unittest

from decomp.mods.lib.films.xt3 import curve_registry as registry

TARGET = Path(__file__).resolve().parents[4] / 'targets/xt3-511.json'
EXPECTED_SHA256 = '9f2c75fd8a16a1d71b9218f6dbd3144b1f11820bcecd3a9608c8cda9f25f95a3'
EXPECTED_STOCK_KEYS = (0, 1, 2, 3, 4, 5, 6, 7, 9, 8, 10, 11, 13, 12, 14, 15)


def branch_target(address, word):
    offset = word & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return address + 8 + offset * 4


class Xt3RawConversionSymbols(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.target = json.loads(TARGET.read_text())
        cls.symbols = {name: int(value, 16) for name, value in cls.target['symbols'].items()}
        try:
            cls.read = staticmethod(registry.firmware_reader('xt3-511'))
            cls.read(cls.symbols['raw_film_table'], 4)
        except Exception as error:
            raise unittest.SkipTest(str(error))

    @classmethod
    def word(cls, address):
        return struct.unpack('<I', cls.read(address, 4))[0]

    def test_target_firmware_sha256(self):
        self.assertEqual(self.target['firmware_sha256'], EXPECTED_SHA256)

    def test_table_digests_and_structure(self):
        expected_digests = (
            ('raw_conversion_table', 28, '5dd0475bc6e82e4cc799d63111c8c1c3c3900eda610cdeed7773d046bd06e989'),
            ('raw_conversion_rows', 160, '4675654653787a9ae3d38a78ac07142ae92e107365aad4079dbd136fe3b7e24a'),
            ('raw_conversion_records', 912, 'd8c5e3e4f9c1ded603c7f62a52e7b47b72b86c3d7005f2ce348d5706e9f3e832'),
            ('raw_film_table', 28, '4812a0ef95b88afd712d2f131f21d32b805d4cccac40bd867ef63e76ae390298'),
            ('raw_film_rows', 136, '36688b0edbf5f726d1e05413e23a14a90b812a686aea72e33d6c6cae770898a9'),
            ('raw_film_records', 768, '39026a277691e1c43430f1121577b1274df9d30e736c3d9e6f577567f63c74bd'),
            ('makernote_rule_table', 184 * 32, 'c6cc5224fc5fb0156ea8857eddd538adf2903486b4d64d440fcf6e8f7bf4aee2'),
        )
        for name, size, digest in expected_digests:
            with self.subTest(name=name):
                data = self.read(self.symbols[name], size)
                self.assertEqual(sha256(data).hexdigest(), digest)

        film_header = struct.unpack('<7I', self.read(self.symbols['raw_film_table'], 28))
        self.assertEqual(film_header[1], 0x50e)
        self.assertEqual(film_header[4], self.symbols['raw_conversion_table'])
        self.assertEqual(film_header[5], self.symbols['raw_film_rows'])
        self.assertEqual(film_header[6], self.symbols['raw_film_records'])

        rows = struct.unpack('<34I', self.read(self.symbols['raw_film_rows'], 136))
        expected = tuple(v for key in EXPECTED_STOCK_KEYS for v in (key, 0)) + (0x7ffffffe, 0)
        self.assertEqual(rows, expected)

    def test_call_sites_and_entries(self):
        calls = (
            ('raw_film_layout_call', 0xebfffa6e, 'raw_film_row_count'),
            ('raw_film_apply_call', 0xeb02797c, 'raw_film_apply'),
            ('raw_conversion_init_call', 0xeb027a9e, 'raw_conversion_init'),
            ('exif_parse_makernote_call', 0xebfff09f, 'exif_parse_tiff_directory'),
        )
        for site_name, expected_word, target_name in calls:
            with self.subTest(site=site_name):
                site = self.symbols[site_name]
                word = self.word(site)
                self.assertEqual(word, expected_word)
                self.assertEqual(branch_target(site, word), self.symbols[target_name])

        slot_call = self.symbols['raw_still_slot_return'] - 4
        slot_word = self.word(slot_call)
        self.assertEqual(slot_word, 0xebfffc6b)
        self.assertEqual(branch_target(slot_call, slot_word), self.symbols['film_slot_for_stored'])

        for name, prologue in (
            ('raw_film_apply', 0xe92d48f0),
            ('raw_conversion_init', 0xe92d4bf0),
            ('raw_film_row_count', 0xe92d4800),
            ('exif_select_ifd_table', 0xe52db004),
            ('exif_ifd_table_count', 0xe52db004),
            ('exif_parse_tiff_directory', 0xe92d4ff0),
        ):
            with self.subTest(entry=name):
                self.assertEqual(self.word(self.symbols[name]), prologue)

    def test_makernote_rule_table_has_filmmode_and_omits_private_tag(self):
        rules = self.read(self.symbols['makernote_rule_table'], 184 * 32)
        tags = [tag for tag, _ in struct.iter_unpack('<H30s', rules)]
        self.assertEqual(len(tags), 184)
        self.assertIn(0x1401, tags)
        self.assertNotIn(0x1f05, tags)

    def test_raw_state_addresses_match_offsets(self):
        self.assertEqual(self.symbols['playback_raw_film'], self.symbols['playback_raw_state'] + 0x07)
        self.assertEqual(self.symbols['playback_raw_mono'], self.symbols['playback_raw_state'] + 0x18)


if __name__ == '__main__':
    unittest.main()
