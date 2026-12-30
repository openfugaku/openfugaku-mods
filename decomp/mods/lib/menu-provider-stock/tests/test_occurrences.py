"""The X70 stock rows as portable names agree with the body's place mapping."""
from pathlib import Path
import json
import re

HERE = Path(__file__).resolve().parent
LIB = HERE.parents[1]
OCCURRENCES = LIB / "stock-menu/exr2/occurrences.json"
ROW_ANCHORS = LIB / "stock-menu/exr2/include/fm_stock_place_nodes.h"
ANCHORS = LIB / "stock-menu/include/fm_stock_menu.h"
ROW_ANCHOR = re.compile(r"X\((\w+), (\w+), (0x[0-9a-fA-F]+|\d+)\)")
ANCHOR = re.compile(r"FM_STOCK_MENU_PLACE_([A-Z][A-Z0-9_]*)")
PAGE_OWNERS = {
    "shooting": "ui_shooting_menu_node",
    "raw_conversion": "ui_raw_conversion_node",
    "setup": "ui_setup_menu_node",
}


def _block(text, macro):
    """A macro list `FM_STOCK_..._ANCHORS(X)` body."""
    return text.split(macro + "(X)", 1)[1].split("\n\n", 1)[0]


def _place(name):
    return name.removeprefix("FM_STOCK_MENU_PLACE_").lower()


def _x70_rows():
    return json.loads(OCCURRENCES.read_text())["firmwares"]["x70-110"]["rows"]


def test_every_row_anchor_binds_the_key_the_occurrence_names():
    header = {_place(name): (owner, int(key, 0))
              for name, owner, key in ROW_ANCHOR.findall(
                  _block(ROW_ANCHORS.read_text(), "FM_STOCK_PLACE_ROWS"))}
    anchors = {_place(name) for name in ANCHOR.findall(ANCHORS.read_text())} - {"none", "count"}
    page_rows = {}
    for name, row in _x70_rows().items():
        if row["anchor"] in header:
            owner, key = header[row["anchor"]]
            assert key == int(row["key"], 0), (name, row["anchor"], row["key"])
            assert owner == PAGE_OWNERS[row["page"]], (name, row["page"], owner)
            continue
        # A row that opens an anchored page is named by that page's anchor:
        # its stock key lives only in the occurrence table.
        assert row["anchor"] in anchors, (name, row["anchor"])
        page_rows[name] = (row["anchor"], int(row["key"], 0))
    assert page_rows == {
        "shooting.edit_custom_setting": ("edit_custom_setting", 0x69),
        "setup.button_dial_setting": ("button_dial", 0x5A),
        "setup.power_management": ("power_management", 0x7A),
        "setup.save_data_set_up": ("save_data", 0x42),
        "setup.screen_set_up": ("screen_setup", 0x79),
    }


def test_every_occurrence_page_is_a_node_anchor_this_body_maps():
    nodes = {_place(name): owner for name, owner in
             _matches(_block(ROW_ANCHORS.read_text(), "FM_STOCK_PLACE_NODES"))}
    for page in {row["page"] for row in _x70_rows().values()}:
        assert nodes.get(page) == PAGE_OWNERS[page], (page, nodes.get(page))


def _matches(block):
    return re.findall(r"X\((\w+), (\w+)\)", block)
