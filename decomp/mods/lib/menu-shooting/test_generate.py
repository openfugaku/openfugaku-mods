"""Stock shooting-menu row counts read at each body's menu node ABI."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[4]

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs

SPEC = importlib.util.spec_from_file_location("menu_shooting_generate", Path(__file__).with_name("generate.py"))
generator = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(generator)


class ShootingRowsTests(unittest.TestCase):
    def test_x70_reads_ilp32_rows(self):
        self.assertEqual(generator.shooting_rows(StockInputs("x70-110")), 33)

    def test_xh2s_reads_lp64_rows(self):
        # IMAGE QUALITY SETTING, the first still-menu page: 16-byte child rows.
        stock = StockInputs("xh2s-730")
        try:
            stock.fact("menu_tree")
        except StockInputError as error:
            self.skipTest(str(error))
        self.assertEqual(generator.shooting_rows(stock), 25)

    def test_child_table_must_belong_to_the_node(self):
        stock = StockInputs("x70-110")
        symbol = stock.symbol
        stock.symbol = lambda name: (symbol("ui_shooting_menu_records")
                                     if name == "ui_shooting_menu_children" else symbol(name))
        with self.assertRaisesRegex(StockInputError, "does not own"):
            generator.shooting_rows(stock)


ANCHORS_SPEC = importlib.util.spec_from_file_location("menu_shooting_anchors", Path(__file__).with_name("anchors.py"))
anchors = importlib.util.module_from_spec(ANCHORS_SPEC)
ANCHORS_SPEC.loader.exec_module(anchors)


class AnchorTests(unittest.TestCase):
    def test_x70_and_x100t_dynamic_range_rows_are_per_body(self):
        for firmware, key in (("x70-110", 0x18), ("x100t-111", 0x17)):
            with self.subTest(firmware=firmware):
                stock = StockInputs(firmware)
                rows = generator.shooting_rows(stock)
                self.assertEqual(anchors.setting_row_key(stock, rows, "UI_SETP_DRANGE"), key)

    def test_an_unknown_anchor_is_not_located_rather_than_a_key_error(self):
        stock = StockInputs("x70-110")
        with self.assertRaisesRegex(StockInputError, "not located: UI_SETP_NO_SUCH_SETTING"):
            anchors.setting_id(stock, "UI_SETP_NO_SUCH_SETTING")

    def test_an_anchor_without_its_row_is_not_located(self):
        stock = StockInputs("x70-110")
        rows = generator.shooting_rows(stock)
        names = stock.setting_names
        # A setting the SHOOTING MENU does not list: zero rows open it.
        absent = next(name for code, name in sorted(names.items())
                      if name.startswith("UI_SETP_") and name not in ("UI_SETP_DRANGE", "UI_SETP_QUALITY")
                      and not any(stock.word(stock.symbol("ui_shooting_menu_children") + row * 8 + 4) and
                                  stock.word(stock.word(stock.symbol("ui_shooting_menu_children") + row * 8 + 4)
                                             + stock.fact("menu_tree")["descriptor"]["fields"]["setting_id"]) == code
                                  for row in range(rows)))
        with self.assertRaisesRegex(StockInputError, "is not located: 0 rows"):
            anchors.setting_row_key(stock, rows, absent)

    def test_row_count_needs_no_anchor(self):
        import tempfile
        with tempfile.TemporaryDirectory() as directory:
            generator.generate(Path(directory), "x70-110")
            header = (Path(directory) / "menu_shooting_target.h").read_text()
        self.assertIn("#define SHOOTING_ROWS 33", header)
        self.assertNotIn("SHOOTING_KEY_", header)


if __name__ == "__main__":
    unittest.main()
