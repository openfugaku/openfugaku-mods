"""Shared native catalogs reject collisions and preserve standalone IDs."""
import json
from pathlib import Path
import tempfile
import unittest

from decomp.mods.lib.native_ui import (NativeCatalogOwner, allocation, contribute,
                                       CATALOG_ALLOCATIONS, plan_allocations)
from decomp.tools.mod_catalog import generate

TARGET=json.loads((Path(__file__).resolve().parents[4]/"targets/x70-110.json").read_text())


class CatalogTests(unittest.TestCase):
    def temporary(self):
        root=Path(__file__).resolve().parents[6]/".tools/catalog-tests"
        root.mkdir(parents=True,exist_ok=True)
        return tempfile.TemporaryDirectory(dir=root)

    def test_allocations_are_disjoint_and_start_after_stock(self):
        texts, bitmaps = set(), set()
        for owner in CATALOG_ALLOCATIONS:
            first, bitmap, count, images = allocation(owner)
            new_texts, new_bitmaps = set(range(first, first+count)), set(range(bitmap, bitmap+images))
            self.assertGreaterEqual(first, 0xde7)
            self.assertGreaterEqual(bitmap, 0xff0006ff)
            self.assertFalse(texts & new_texts)
            self.assertFalse(bitmaps & new_bitmaps)
            texts |= new_texts
            bitmaps |= new_bitmaps
        self.assertEqual(list(CATALOG_ALLOCATIONS), list(NativeCatalogOwner))
        self.assertEqual(allocation(NativeCatalogOwner.ASPECT_RATIO)[1:], (0xff000729, 0, 3))
        with self.assertRaisesRegex(ValueError, 'Undeclared'):
            allocation('unknown')

    def test_target_planner_preserves_x70_ranges(self):
        planned = plan_allocations(0xde6, 0x6fe)
        for owner in CATALOG_ALLOCATIONS:
            self.assertEqual(planned[owner], allocation(owner))

    def test_target_planner_shifts_bitmap_ranges_past_xt1_stock(self):
        planned = plan_allocations(0xadf, 0xc2a)
        self.assertEqual(planned[NativeCatalogOwner.FILMS],
                         (0xde7, 0xff000c2b, 256, 34))
        self.assertEqual(planned[NativeCatalogOwner.ADDED_PHOTOMETRY],
                         (0xee7, 0xff000c4d, 8, 8))
        self.assertEqual(planned[NativeCatalogOwner.ASPECT_RATIO],
                         (0xeef, 0xff000c55, 0, 3))
        self.assert_disjoint(planned)

    def test_target_planner_keeps_x70_ranges_for_smaller_stock(self):
        planned = plan_allocations(0xadf, 0x200)
        for owner in CATALOG_ALLOCATIONS:
            self.assertEqual(planned[owner], allocation(owner))

    def test_target_planner_accepts_last_fitting_ids_and_rejects_overflow(self):
        total_texts = sum(texts for texts, _ in CATALOG_ALLOCATIONS.values())
        total_bitmaps = sum(bitmaps for _, bitmaps in CATALOG_ALLOCATIONS.values())
        text_last = 0xffff - total_texts
        bitmap_last = 0xffff - total_bitmaps
        text_plan = plan_allocations(text_last, 0x6fe)
        bitmap_plan = plan_allocations(0xde6, bitmap_last)
        last_text_owner = list(CATALOG_ALLOCATIONS)[-1]
        self.assertEqual(text_plan[last_text_owner][0] + text_plan[last_text_owner][2] - 1,
                         0xffff)
        self.assertEqual((bitmap_plan[last_text_owner][1] & 0xffffff) +
                         bitmap_plan[last_text_owner][3] - 1, 0xffff)
        with self.assertRaisesRegex(ValueError, 'text catalog allocation exceeds'):
            plan_allocations(text_last + 1, 0x6fe)
        with self.assertRaisesRegex(ValueError, 'bitmap catalog allocation exceeds'):
            plan_allocations(0xde6, bitmap_last + 1)

    def test_target_planner_rejects_invalid_stock_boundaries(self):
        for text_last, bitmap_last in ((-1, 0), (0, -1), (0x10000, 0),
                                       (0, 0x10000), (True, 0), (0, 1.5)):
            with self.subTest(text_last=text_last, bitmap_last=bitmap_last):
                with self.assertRaisesRegex(ValueError, 'Invalid stock'):
                    plan_allocations(text_last, bitmap_last)

    def assert_disjoint(self, planned):
        texts, bitmaps = set(), set()
        for owner, (text, bitmap, text_count, bitmap_count) in planned.items():
            new_texts = set(range(text, text + text_count))
            new_bitmaps = set(range(bitmap, bitmap + bitmap_count))
            self.assertFalse(texts & new_texts, owner)
            self.assertFalse(bitmaps & new_bitmaps, owner)
            texts |= new_texts
            bitmaps |= new_bitmaps

    def test_contributor_must_fit_whole_records_in_its_declared_range(self):
        with self.temporary() as directory:
            with self.assertRaisesRegex(ValueError, 'capacity mismatch'):
                contribute(Path(directory), NativeCatalogOwner.ADDED_PHOTOMETRY, bytes(65), [])

    def test_owner_collects_selected_contributions_independent_of_order(self):
        with self.temporary() as directory:
            work = Path(directory)
            (work/'generated').mkdir()
            mods = []
            for owner in CATALOG_ALLOCATIONS:
                _, _, count, images = allocation(owner)
                out = work/'src'/owner.value/'gen'
                out.mkdir(parents=True)
                contribute(out, owner, bytes([len(mods)+1])*count*66, [
                    dict(symbol=owner.value.replace('-', '_').replace('/', '_')+str(index), width=36, height=36)
                    for index in range(images)])
                mods.append(dict(name=owner.value, assets=True))
            generate(mods, work, TARGET)
            combined = (work/'generated/x70_native_catalog.c.inc').read_text()
            generate(list(reversed(mods)), work, TARGET)
            reverse = (work/'generated/x70_native_catalog.c.inc').read_text()
            # Extern declaration order follows object order; the actual tables
            # and every stock bound/pointer stay identical.
            self.assertEqual([line for line in combined.splitlines() if not line.startswith('extern')],
                             [line for line in reverse.splitlines() if not line.startswith('extern')])
            for mod in mods:
                generate([mod], work, TARGET)
                result = (work/'generated/x70_native_catalog.c.inc').read_text()
                self.assertIn(mod['name'].replace('-', '_').replace('/', '_')+'0', result)
                for other in mods:
                    if other is not mod:
                        self.assertNotIn(other['name'].replace('-', '_').replace('/', '_')+'0', result)
            missing = work/'src/lib-exposure/exr2/added-photometry/gen/native-catalog.json'
            data = json.loads(missing.read_text())
            data['owner'] = NativeCatalogOwner.FILMS.value
            missing.write_text(json.dumps(data))
            with self.assertRaisesRegex(ValueError, 'foreign'):
                generate(mods, work, TARGET)


if __name__ == '__main__':
    unittest.main()
