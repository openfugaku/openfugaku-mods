"""Host check of lib/focal/xpp-menu-model's Q tile assignment: a tile takes a row of stock's own function list
through stock's getter and applier for that tile, in the slot set stock's routine names (quick_assign_check.c)."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
MODS = LIB.parents[2]
ROOT = MODS.parents[1]

# The stock table header and row list of lib/menu's generated layout, with the Fn button byte, the edited Q slot
# byte and the Q tile word the target's menu_layout.ui_info names (here variables of the check).
LISTS = HostHeader("xpp_menu_lists.h", """
    struct menu_row { unsigned int key, child; };
    struct menu_resource { unsigned int words[12]; };
    struct menu_table {
        unsigned short index;
        unsigned char kind, flags;
        unsigned short property, reserved;
        unsigned int rows_per_page, zero, parent;
        const struct menu_row *rows;
        const struct menu_resource *resources;
        unsigned int id;
    };
    #define XPP_MENU_ROW_END 0x7ffffffeu
    #define XPP_STOCK_QUICK_ROWS 5
    extern volatile unsigned char check_fn_index, check_quick_slot;
    #define XPP_UI_INFO_FN_INDEX (&check_fn_index)
    #define XPP_UI_INFO_QUICK_SLOT (&check_quick_slot)
    extern volatile unsigned int check_quick_tile;
    #define XPP_UI_INFO_QUICK_TILE (&check_quick_tile)
""")
INCLUDES = (
    LISTS,
    HostHeader("focal_components.h", '#include "focal_list_page.h"'),
    LIB,
    LIB / "include",
    MODS / "lib/menu/xpp/include",
    MODS / "lib/menu-kind/include",
    MODS / "lib/focal/components/include",
)
# The check's stock tables carry the X-T3's ids, so the sources take that body's target facts, as its build does.
FLAGS = ("-std=gnu11", "-Wall", "-Wextra", "-include", str(MODS / "targets/xt3-511.h"))


def _check(name, *defines):
    objects = (
        # A row's child word is a 32-bit stock address; the check reads no child table.
        HostObject(LIB / "xt3_quick_model.c", (*FLAGS, *defines, "-Wno-int-to-pointer-cast"), INCLUDES,
                   optional_warnings=False),
        HostObject(LIB / "tests/quick_assign_check.c", (*FLAGS, *defines, "-Werror"), INCLUDES,
                   optional_warnings=False),
        HostObject(LIB / "xt3_quick_movie_none.c", (*FLAGS, "-Werror"), INCLUDES, optional_warnings=False),
    )
    executable = HostBuilder(ROOT, cc="cc").build_check(HostLink(name, objects))
    subprocess.run([executable], check=True, timeout=10)


def test_a_tile_takes_a_row_of_stocks_list_in_the_slot_set_stock_names():
    _check("xpp-menu-model-quick-assign")


def test_a_first_tile_stock_fixes_shows_its_popup_and_takes_no_function():
    # The X-S10 3.11's fact (decomp/mods/targets/xs10-311.json): stock's Q screen gives tile 1 item 0x59.
    _check("xpp-menu-model-quick-assign-fixed-first", "-DFOCAL_XT3_QUICK_FIRST_TILE_ITEM=0x59")
