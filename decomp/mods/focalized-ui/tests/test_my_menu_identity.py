"""Round-trip the generated catalog through the X-T20 identity adapter."""
import importlib.util
import json
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

FOCAL = Path(__file__).resolve().parents[1]
MODS = FOCAL.parent
ROOT = MODS.parents[1]
STOCK = MODS / "lib/menu-provider-stock/xpp"


def test_stock_identity_round_trip():
    spec = importlib.util.spec_from_file_location("stock_catalog", STOCK / "gen_my_menu_stock.py")
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)
    rows = json.loads(generator.CATALOG.read_text())["firmwares"]["xt20-211"]["rows"]
    lines = list(generator.generate(rows))
    assert len(lines) == len(rows)
    includes = (
        HostHeader("my_menu_stock.generated.h", "\n".join(lines)),
        HostHeader("xpp_menu_entries.h", "const char *xpp_menu_row_identity(unsigned int key);"),
        HostHeader("focal_list_page.h", "#define FOCAL_TEXT_BYTES 64"),
        HostHeader("xpp_menu_lists.h", """
            struct menu_row { unsigned int key; };
            struct menu_table { struct menu_row *rows; unsigned int count; };
        """),
        HostHeader("xpp_focal_menu.h", """
            struct menu_table;
            unsigned int FM_XppStock_tableRows(const struct menu_table *table);
            unsigned int FM_XppStock_captionGlyph(const char *text);
        """),
        *(MODS / "lib" / library / "include" for library in (
            "actions", "menu", "menu-kind", "menu-tree", "menu/rows-xpp", "my-menu", "stock-menu"
        )),
    )
    obj = HostObject(FOCAL / "tests/my_menu_identity_check.c",
                     ("-std=c11", "-Wall", "-Wextra", "-Werror", "-DFM_XT20_STOCK_MENU", "-DFM_XPP_NATIVE_FOCAL_MENU",
                      "-DXPP_MENU_LAYOUT"), includes,
                     optional_warnings=False)
    executable = HostBuilder(ROOT, cc="cc").build_check(HostLink("my-menu-stock-identity", (obj,)))
    subprocess.run([executable], check=True, timeout=10)
