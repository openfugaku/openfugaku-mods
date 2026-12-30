"""Fixed-memory target assets and selection-policy checks."""
import contextlib
import importlib.util
import io
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[5]

from decomp.tools import modassets

GENERATOR_PATH = Path(__file__).resolve().parents[1] / "generate.py"
SPEC = importlib.util.spec_from_file_location("fixed_memory_generate", GENERATOR_PATH)
generator = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(generator)


class FixedMemoryAssetTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from tools.bringup.locators import memory_map
        from tools.bringup.locators.corpus import Corpus

        cls.corpus = Corpus("x70-110")
        cls.layout = memory_map.locate(cls.corpus)
        cls.recording = cls.layout["recording"]
        cls.mode_zero, cls.arena = generator._arena_group(cls.recording)

    def test_x70_assets_match_the_plan(self):
        target = json.loads((ROOT / "decomp/mods/targets/x70-110.json").read_text())
        mod_dir = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            generated = modassets.generate(mod_dir, output, target=target)
            header = (output / "fixed_memory_target.generated.h").read_text()
            moves = (output / "fixed_memory_relocations.generated.c").read_text()
        self.assertIn("#define FM_FIXED_MEMORY_PHYSICAL   0x1c229d60u", header)
        self.assertIn("#define FM_FIXED_LOAN_START        0x1bd75720u", header)
        self.assertIn("#define FM_FIXED_MEMORY_BYTES      0x00968c80u", header)
        self.assertIn("extern unsigned char record_object_slot_descriptors[];", moves)
        self.assertIn(
            "FM_HOOK_WORD((unsigned int)record_object_slot_descriptors + 0x267cu, "
            "0x475b4000u, 0x5b49b660u, FM_PHASE_MAIN);", moves)
        self.assertIn("decomp/mods/lib/fixed-memory/request.json", generated["inputs"])
        self.assertIn("tools/bringup/locators/record_slot_descriptors.py", generated["inputs"])

    def test_unpinned_policy_takes_the_highest_valid_run(self):
        with tempfile.TemporaryDirectory() as temporary:
            request = Path(temporary) / "request.json"
            request.write_text('{"schema": 1, "bytes": 9437184}')
            with patch.object(generator, "LIBRARY", Path(temporary)):
                decision = generator.plan("x70-110")
        self.assertEqual(decision["arena"]["physical"], 0x1C484080)
        self.assertEqual(decision["arena"]["bytes"], 0x968C80)
        self.assertEqual([row["replacement"] for row in decision["relocations"]], [0x075B4000])

    def test_preferred_run_accepts_the_agreed_tiles(self):
        reservation, = [row for row in self.layout["fixed_reservations"]
                        if row["name"] == "wireless_catalog"]
        blocked = [(reservation["address"], reservation["address"] + reservation["size"])]
        with self.assertRaisesRegex(generator.FixedMemoryError, "overlap"):
            generator._preferred_run(self.arena, 0x900000, blocked, [78, 79, 80, 81])
        runs = generator._slot_runs(self.arena, 0x900000, blocked, [65, 66, 67, 68])
        self.assertEqual(len(runs), 1)
        self.assertEqual(runs[0][3], 0x1C229D60)
        self.assertEqual(runs[0][4] - runs[0][3], 0x968C80)

    def test_xe2_arena_excludes_stock_hdmi_surfaces(self):
        decision = generator.plan("xe2-411")
        layout = decision["layout"]
        reserved = {row["address"]: row["size"] for row in layout["fixed_reservations"]
                    if row["name"].startswith("render_surface_")}
        # Stage 3 uses 960 x 544. Stage 4 reuses all three bases at 1280 x 720.
        for address in (0x1E834F40, 0x1F01DF40, 0x1F807000):
            self.assertEqual(reserved[address], 1280 * 720 * 4)
        spans = [(start, start + size) for start, size in reserved.items()]
        arena = decision["arena"]
        self.assertFalse(generator._overlaps_any(
            (arena["physical"], arena["physical"] + arena["bytes"]), spans))
        _, group = generator._arena_group(layout["recording"])
        with self.assertRaisesRegex(generator.FixedMemoryError, "overlap"):
            generator._preferred_run(group, arena["request_bytes"], spans,
                                     [116, 117, 118, 119, 120, 121])

    def test_preferred_slots_are_validated(self):
        cases = (
            {"slots": []},
            {"slots": {"x70-110": []}},
            {"slots": {"x70-110": [78, 78]}},
            {"slots": {"x70-110": [79, 78]}},
            {"slots": {"x70-110": [0, 1]}},
            {"slots": {"x70-110": [78, "79"]}},
            {"slots": {"x70-110": [78.0, 79]}},
        )
        for request in cases:
            with self.subTest(request=request):
                with self.assertRaises(generator.FixedMemoryError):
                    generator._slot_preferences(request, "x70-110")
        self.assertIsNone(generator._slot_preferences({"slots": {"xe2-411": [1]}}, "x70-110"))
        with self.assertRaises(generator.FixedMemoryError):
            generator._preferred_run(self.arena, 0x900000, [], [78, 79, 80, 82])
        with self.assertRaises(generator.FixedMemoryError):
            generator._preferred_run(self.arena, 0x900000, [], [78, 79, 80, 500])
        with self.assertRaises(generator.FixedMemoryError):
            generator._preferred_run(self.arena, 0x10000000, [], [78, 79, 80, 81])
        with self.assertRaises(generator.FixedMemoryError):
            generator._preferred_run(self.arena, 0x900000,
                                     [(0x1E0BE600, 0x1E0BE700)], [78, 79, 80, 81])

    def test_request_policy_is_validated(self):
        for request in ({}, {"schema": 2, "bytes": 9437184},
                        {"schema": 1}, {"schema": 1, "bytes": 0},
                        {"schema": 1, "bytes": "0x900000"},
                        {"schema": 1, "bytes": True}):
            with self.subTest(request=request):
                with self.assertRaises(generator.FixedMemoryError):
                    generator._policy(request)
        self.assertEqual(generator._policy({"schema": 1, "bytes": 9437184}), 9437184)

    def test_relocated_clients_in_one_mode_do_not_overlap(self):
        mode = next(row for row in self.recording["modes"] if row["mode"] == 2)
        client = next(row for row in mode["clients"] if row["group"] == 41)
        other_claims = [(row[0], row[1]) for other in self.recording["modes"]
                        if other["mode"] != mode["mode"]
                        for item in other["clients"] for row in generator._client_spans(item)]
        slot, first = generator._relocation_candidate(
            mode, client, other_claims, [], self.layout["dram_size"])
        size = generator._number(slot["size"])
        slot, second = generator._relocation_candidate(
            mode, client, other_claims, [(first, first + size)], self.layout["dram_size"])
        self.assertFalse(first < second + size and second < first + size)
        self.assertNotEqual(first, second)

    def test_stock_panorama_address_is_stored_only_at_its_descriptor(self):
        places = generator._literal_occurrences(self.corpus, 0x5B49B660)
        self.assertEqual([address for _, address in places], [0x13C4900])

    def test_report_prints_one_line_per_body_and_survives_refusals(self):
        planned = {"arena": {"group": 34, "slots": [77, 78, 79, 80],
                             "physical": 0x1E0BE600, "bytes": 0x968C80},
                  "relocations": []}

        def decide(firmware_id):
            if firmware_id == "x20-103":
                raise generator.FixedMemoryError("no run")
            return planned

        with patch.object(generator, "latest_exr2", return_value=["x70-110", "x20-103", "xe2-411"]), \
                patch.object(generator, "plan", side_effect=decide):
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                self.assertEqual(generator.main(["--all-exr2"]), 0)
        lines = output.getvalue().splitlines()
        self.assertEqual(len(lines), 3)
        self.assertTrue(lines[0].startswith("x70-110 planned:"))
        self.assertEqual(lines[1], "x20-103 refused: no run")
        self.assertTrue(lines[2].startswith("xe2-411 planned:"))


if __name__ == "__main__":
    unittest.main()
