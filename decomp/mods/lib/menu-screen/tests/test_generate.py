"""Selected-firmware stock SCREEN SET-UP row extents."""
import importlib.util
import hashlib
import json
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[5]

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs
from decomp.tools import modassets
from tools import stock_facts

GENERATOR_PATH = Path(__file__).resolve().parents[1] / "generate.py"
SPEC = importlib.util.spec_from_file_location("menu_screen_generate", GENERATOR_PATH)
menu_screen_generator = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(menu_screen_generator)


class MenuScreenAssetGenerationTests(unittest.TestCase):
    def _assert_native_contract(self, proof, inputs, firmware_id):
        selected = StockInputs(firmware_id)
        self.assertEqual(proof["firmware_id"], firmware_id)
        self.assertEqual(proof["semantic_role"], "ui_screen_setup_node")
        self.assertEqual(proof["proof_kind"], "checked-native-node")
        self.assertEqual(proof["firmware_sha256"], selected.entry["source"]["sha256"])
        self.assertEqual(proof["firmware_sha256"], selected.target["firmware_sha256"])
        for field, symbol in zip(("node", "children", "records"), menu_screen_generator.STOCK_SYMBOLS):
            self.assertEqual(proof[field], selected.symbol(symbol))
        fields = selected.native_node(proof["node"])
        self.assertEqual(fields[6:8], (proof["children"], proof["records"]))
        tree = selected.fact("menu_tree")
        setup = tree["nodes"][str(tree["roles"]["setup"])]
        self.assertEqual(fields[5], setup["address"])
        parents = [(key, child) for key, child in selected.menu_children(setup["children"], 1024)
                   if child == proof["node"]]
        self.assertEqual(parents, [(proof["setup_key"], proof["node"])])
        rows = selected.menu_children(proof["children"], 1024)
        self.assertEqual(len(rows), proof["stock_rows"])
        self.assertTrue(all(child for _, child in rows))
        for path, digest in selected.inputs.items():
            self.assertEqual(inputs[path], digest)
            self.assertEqual(digest, hashlib.sha256((ROOT / path).read_bytes()).hexdigest())
        self.assertNotIn(stock_facts.facts_input("x70-110"), inputs)

    def _assert_generated_layout(self, output, inputs, firmware_id):
        proof = json.loads((output / "menu_screen_layout.generated.json").read_text())
        header = (output / "menu_screen_layout.generated.h").read_text()
        expected_rows = {"x70-110": 10, "xe2-411": 11, "xe2s-111": 11, "x30-103": 12}
        self.assertEqual(proof["firmware_id"], firmware_id)
        self.assertEqual(proof["semantic_role"], "ui_screen_setup_node")
        self.assertEqual(proof["stock_rows"], expected_rows[firmware_id])
        native = firmware_id in menu_screen_generator.NATIVE_NODE_TARGETS
        if native:
            self._assert_native_contract(proof, inputs, firmware_id)
        else:
            self.assertEqual(proof["target"]["node"]["row_count"], expected_rows[firmware_id])
            self.assertIn("child_key", proof["source"]["path"])
            self.assertIn("child_key", proof["target"]["path"])
            self.assertEqual(proof["target"]["node"]["fields"]["parent_pointer"],
                             proof["target"]["root"]["address"])
            self.assertEqual(len(proof["target"]["node"]["children_sha256"]), 64)
            self.assertEqual(len(proof["target"]["node"]["records_sha256"]), 64)
        self.assertIn(f"#define MENU_SCREEN_STOCK_ROWS {expected_rows[firmware_id]}u", header)
        source = (Path(__file__).resolve().parents[1] / "screen.c").read_text()
        self.assertIn('#include "menu_screen_layout.generated.h"', source)
        self.assertIn("STOCK_ROWS = MENU_SCREEN_STOCK_ROWS", source)
        self.assertNotIn("_S_", header)
        self.assertFalse((output / "menu_screen_layout.generated.S").exists())
        if native:
            return
        for path in (
                "decomp/mods/lib/menu-screen/assets.json",
                "decomp/mods/lib/menu-screen/generate.py",
                "decomp/mods/lib/menu-screen/lib.json",
                "decomp/mods/lib/menu-screen/screen.c",
                "decomp/mods/lib/menu/include/x70_menu.h",
                "decomp/mods/lib/resources/stock_choice_inputs.py",
                "tools/bringup/locators/menu_layout.py",
                "tools/bringup/locators/menu_data.py",
                "tools/firmware_registry.py", "uv.lock"):
            self.assertIn(path, inputs)
        self.assertIn(stock_facts.facts_input("x70-110"), inputs)
        if firmware_id == "x70-110":
            self.assertNotIn(stock_facts.facts_input("xe2-411"), inputs)
            self.assertNotIn(stock_facts.facts_input("xe2s-111"), inputs)
        elif firmware_id == "xe2-411":
            self.assertIn(stock_facts.facts_input("xe2-411"), inputs)
        elif firmware_id == "xe2s-111":
            self.assertIn(stock_facts.facts_input("xe2s-111"), inputs)
        else:
            self.assertIn(stock_facts.facts_input("x30-103"), inputs)

    def _check_generated_layout(self, firmware_id):
        library = GENERATOR_PATH.parent
        with tempfile.TemporaryDirectory() as temporary:
            target = json.loads((ROOT / "decomp/mods/targets" / f"{firmware_id}.json").read_text())
            output = Path(temporary)
            result = modassets.generate(library, output, target=target)
            self.assertIn("menu_screen_layout.generated.h", result["outputs"])
            self.assertIn("menu_screen_layout.generated.json", result["outputs"])
            self._assert_generated_layout(output, result["inputs"], firmware_id)

    def test_target_asset_protocol_x70(self):
        self._check_generated_layout("x70-110")

    def test_target_asset_protocol_xe2(self):
        self._check_generated_layout("xe2-411")

    def test_target_asset_protocol_xe2s(self):
        self._check_generated_layout("xe2s-111")

    def test_target_asset_protocol_x30(self):
        self._check_generated_layout("x30-103")

    def test_x70_generation_does_not_open_an_exr_ii_corpus(self):
        from tools import corpus
        with tempfile.TemporaryDirectory() as temporary, patch.object(
                corpus, "open_index", side_effect=AssertionError("source generation opened a corpus index")):
            menu_screen_generator.generate(Path(temporary), "x70-110")

    def test_changed_ordinary_binding_refuses_before_writing_outputs(self):
        source = StockInputs("x70-110")
        selected = StockInputs("xe2-411")
        selected.rows = dict(selected.rows)
        selected.rows["ui_screen_setup_children"] = dict(
            selected.rows["ui_screen_setup_children"], other_address="0x00a8901c")
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / "generated"
            with patch.object(menu_screen_generator, "StockInputs",
                              side_effect=lambda firmware_id: source if firmware_id == "x70-110" else selected), \
                    self.assertRaisesRegex(StockInputError, "ordinary symbol-map|mapped SCREEN SET-UP children"):
                menu_screen_generator.generate(output, "xe2-411")
            self.assertFalse(output.exists())

    def test_missing_ordinary_binding_refuses(self):
        source = StockInputs("x70-110")
        selected = StockInputs("xe2s-111")
        selected.rows = dict(selected.rows)
        selected.rows.pop("ui_screen_setup_records")
        with self.assertRaisesRegex(StockInputError, "ordinary symbol map lacks ui_screen_setup_records"):
            menu_screen_generator._checked_contract(source, selected)

    def test_changed_declared_input_during_proof_refuses_before_writing(self):
        source = StockInputs("x70-110")
        selected = StockInputs("xe2-411")
        temporary_root = ROOT / ".tools/test-inputs/menu-screen"
        temporary_root.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=temporary_root) as temporary:
            changed_input = Path(temporary) / "declared-input.json"
            changed_input.write_bytes(b"before")
            relative = str(changed_input.relative_to(ROOT))
            source.inputs[relative] = hashlib.sha256(changed_input.read_bytes()).hexdigest()

            def change_during_proof(_source, _selected):
                changed_input.write_bytes(b"changed")
                return {"stock_rows": 11}

            with tempfile.TemporaryDirectory() as output_root:
                output = Path(output_root) / "generated"
                with patch.object(menu_screen_generator, "StockInputs",
                                  side_effect=lambda firmware_id: source if firmware_id == "x70-110" else selected), \
                        patch.object(menu_screen_generator, "_checked_contract",
                                     side_effect=change_during_proof), \
                        self.assertRaisesRegex(StockInputError, "declared generator input changed"):
                    menu_screen_generator.generate(output, "xe2-411")
                self.assertFalse(output.exists())

    def test_corrupted_mapped_section_refuses_against_manifest_hash(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "mapped.bin").write_bytes(b"evil")
            section = dict(file="mapped.bin", address=0x1000, size=4,
                           sha256=hashlib.sha256(b"good").hexdigest())
            firmware = SimpleNamespace(firmware_id="fixture", spans=[(0x1000, b"good")])
            with patch.object(menu_screen_generator, "ROOT", root), \
                    self.assertRaisesRegex(StockInputError, "mapped main section hash differs"):
                menu_screen_generator._mapped_section_input(firmware, section)


if __name__ == "__main__":
    unittest.main()
