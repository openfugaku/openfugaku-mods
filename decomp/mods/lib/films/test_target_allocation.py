"""Films catalog IDs follow the selected firmware's checked stock limits."""
import hashlib
import importlib.util
from pathlib import Path
import struct
import unittest
from unittest.mock import patch

DIRECTORY = Path(__file__).resolve().parent
ROOT = DIRECTORY.parents[3]

from decomp.mods.lib.films import ui_assets
from tools import firmware_registry as registry, stock_facts

spec = importlib.util.spec_from_file_location('films_target_generate', DIRECTORY/'generate.py')
films_generate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(films_generate)


def ui_asset_fixture():
    """Build a small pair of catalogs for the ten vector icons and captions."""
    decoded = bytearray(0x23000)
    inverted = bytearray(0xa0000)
    resource_base = 0x300000
    catalog_offset = 0xbfb0
    catalog_count = 0x114a
    icon_rows = []
    for style, ids in ui_assets.ICONS.items():
        size = (36, 36) if style == 'picker' else (80, 48)
        for profile, ident in enumerate(ids):
            offset = 0x20000 + len(icon_rows)*0x40
            pointer = resource_base + offset
            struct.pack_into('<HHIQ', decoded, catalog_offset + ident*16,
                             *size, 1, pointer)
            decoded[offset:offset+12] = b'GVFF' + bytes(4) + b'\x02\x00\x01\x00'
            icon_rows.append((style, profile, pointer))
    sentinel_offset = 0x20000 + len(icon_rows)*0x40
    struct.pack_into('<HHIQ', decoded, catalog_offset + (catalog_count-1)*16,
                     0, 0, 0, resource_base+sentinel_offset)

    language_dat = 0x40000
    descriptions = (1, 2, 3, 4, 5)
    for index, ident in enumerate(descriptions):
        catalog = language_dat + ident*16
        record = 0x50000 + index*16
        text = 0x80000 + index*16
        inverted[catalog+2] = 1
        struct.pack_into('<Q', inverted, catalog+8, record-language_dat)
        struct.pack_into('<Q', inverted, record, text-language_dat)
        raw = f'D{index}'.encode('utf-16le') + b'\0\0'
        inverted[text:text+10] = raw.ljust(10, b'\0')
    return decoded, inverted, resource_base, catalog_offset, language_dat, descriptions


class FilmsTargetAllocationTests(unittest.TestCase):
    def test_catalog_ranges_follow_selected_firmware(self):
        expected = {
            'x70-110': (0xde7, 0xff0006ff, 256, 34),
            'xt1-552': (0xde7, 0xff000c2b, 256, 34),
        }
        for firmware_id, allocation in expected.items():
            with self.subTest(firmware=firmware_id):
                actual, inputs = films_generate.catalog_allocation(firmware_id)
                self.assertEqual(actual, allocation)
                facts = stock_facts.firmware_file(registry.load(firmware_id), 'facts.json')
                self.assertIn(str(facts.relative_to(ROOT)), inputs)
                self.assertIn('decomp/mods/lib/native_ui.py', inputs)

    def test_extracted_icon_ids_start_at_the_selected_target_range(self):
        decoded, inverted, resource_base, catalog_offset, language_dat, descriptions = ui_asset_fixture()
        bases = (0xff0006ff, 0xff000c2b)
        with patch.multiple(ui_assets,
                            RESOURCE_BASE=resource_base,
                            CATALOG_OFFSET=catalog_offset,
                            CATALOG_COUNT=0x114a,
                            LANGUAGE_DAT=language_dat,
                            LANGUAGE_BASE=0,
                            DESCRIPTIONS=descriptions):
            for bitmap_first in bases:
                with self.subTest(bitmap_first=hex(bitmap_first)):
                    icons, _ = ui_assets.extract(
                        inverted, decoded,
                        lambda data: hashlib.sha256(data).hexdigest(),
                        bitmap_first=bitmap_first)
                    self.assertEqual([icon['resource'] for icon in icons],
                                     list(range(bitmap_first, bitmap_first+10)))


if __name__ == '__main__':
    unittest.main()
