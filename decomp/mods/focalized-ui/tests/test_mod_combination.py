"""Verified stock-word compatibility check for the shipped mods."""
import json
from collections import Counter
from pathlib import Path
import unittest


MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]
TARGET = "x70-110"
MODS = json.loads((ROOT / "decomp/mods/fujimod.json").read_text())["mods"]
# One availability check covers the whole selection; the groups only split
# its report into separate test cases, in shipped order.
GROUP_COUNT = 9
AVAILABILITY_GROUPS = tuple(MODS[index * len(MODS) // GROUP_COUNT:
                                 (index + 1) * len(MODS) // GROUP_COUNT]
                            for index in range(GROUP_COUNT))

from decomp.mods.lib.tests import modtest


class ModCombinationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.output = modtest.shared("x70-release")
        cls.manifest = modtest.load_manifest(cls.output)
        cls.availability = {
            item["name"]: item for item in cls.manifest["availability"]
        }
        if set(cls.availability) != set(MODS):
            raise AssertionError("availability check did not cover every shipped mod")

    def assert_mods_available(self, mods):
        unavailable = {
            name: [reason.get("message", str(reason))
                   for reason in self.availability[name].get("reasons", [])]
            for name in mods if not self.availability[name].get("available")
        }
        self.assertFalse(unavailable, f"mods excluded from the check: {unavailable}")

    def test_shipped_mod_names_are_unique(self):
        self.assertEqual(len(MODS), len(set(MODS)),
                         "mod selection must contain unique names")
        grouped = [name for group in AVAILABILITY_GROUPS for name in group]
        self.assertEqual(Counter(grouped), Counter(MODS),
                         "availability groups must check every mod exactly once")

    def test_first_shipped_mod_group_is_available(self):
        self.assert_mods_available(AVAILABILITY_GROUPS[0])

    def test_second_shipped_mod_group_is_available(self):
        self.assert_mods_available(AVAILABILITY_GROUPS[1])

    def test_third_shipped_mod_group_is_available(self):
        self.assert_mods_available(AVAILABILITY_GROUPS[2])

    def test_fourth_shipped_mod_group_is_available(self):
        self.assert_mods_available(AVAILABILITY_GROUPS[3])

    def test_fifth_shipped_mod_group_is_available(self):
        self.assert_mods_available(AVAILABILITY_GROUPS[4])

    def test_sixth_shipped_mod_group_is_available(self):
        self.assert_mods_available(AVAILABILITY_GROUPS[5])

    def test_seventh_shipped_mod_group_is_available(self):
        self.assert_mods_available(AVAILABILITY_GROUPS[6])

    def test_eighth_shipped_mod_group_is_available(self):
        self.assert_mods_available(AVAILABILITY_GROUPS[7])

    def test_ninth_shipped_mod_group_is_available(self):
        self.assert_mods_available(AVAILABILITY_GROUPS[8])

    def test_shipped_mods_have_unique_verified_stock_word_writes(self):
        manifest_path = self.output / "manifest.json"
        self.assertTrue(manifest_path.is_file(), "Ninja build did not produce a manifest")
        manifest = modtest.load_manifest(self.output)

        self.assertEqual([item["name"] for item in manifest["availability"]], MODS)

        checked_words = manifest.get("words", [])
        addresses = [int(word["address"], 16) for word in checked_words if "address" in word]
        duplicates = sorted(address for address, count in Counter(addresses).items() if count > 1)
        self.assertFalse(
            duplicates,
            "multiple mods write stock words at "
            + ", ".join(f"0x{address:08x}" for address in duplicates),
        )

        selection_tree = [word for word in checked_words
                          if int(word["address"], 16) == 0x019E8A7C]
        self.assertEqual(len(selection_tree), 1)
        self.assertEqual(selection_tree[0].get("mod"), "lib-menu")


if __name__ == "__main__":
    unittest.main()
