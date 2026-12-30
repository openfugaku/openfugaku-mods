"""Host check of lib/focal/xpp-menu-model's value lists: a long Fn value list opens its picker, each
FUNCTION (Fn) SETTING button row lists, holds and applies its own button's setting, and a scale's positions
read the number stock's row draws, not their keys. A mod's list with no value in use has no current choice
(choices_check.c)."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
MODS = LIB.parents[2]
ROOT = MODS.parents[1]

# The stock table header and row list of lib/menu's generated layout, with the Fn button byte the target's
# menu_layout.ui_info.fn_index names (here a variable of the check).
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
    extern volatile unsigned char check_fn_index;
    #define XPP_UI_INFO_FN_INDEX (&check_fn_index)
""")
INCLUDES = (
    LISTS,
    HostHeader("focal_components.h", '#include "focal_list_page.h"'),
    LIB / "include",
    MODS / "lib/menu/xpp/include",
    MODS / "lib/menu-kind/include",
    MODS / "lib/focal/components/include",
)
FLAGS = ("-std=c11", "-Wall", "-Wextra")


def test_fn_rows_list_hold_and_apply_their_own_button():
    objects = (
        # A row's child word is a 32-bit stock address; the check maps it to its host tables itself.
        HostObject(LIB / "model.c", (*FLAGS, "-DFocalized_xppRowChild=model_row_child", "-Wno-attributes",
                                     "-Wno-int-to-pointer-cast", "-Wno-sign-compare"), INCLUDES,
                   optional_warnings=False),
        HostObject(LIB / "choices.c", FLAGS, INCLUDES, optional_warnings=False),
        # The apply of the bodies without the stock settings rows service: stock's setparam path.
        HostObject(LIB / "choices_apply_setparam.c", FLAGS, INCLUDES, optional_warnings=False),
        HostObject(LIB / "placeholder.c", FLAGS, INCLUDES, optional_warnings=False),
        HostObject(LIB / "tests/choices_check.c", (*FLAGS, "-Werror"), INCLUDES, optional_warnings=False),
    )
    executable = HostBuilder(ROOT, cc="cc").build_check(HostLink("xpp-menu-model-choices", objects))
    subprocess.run([executable], check=True, timeout=10)
