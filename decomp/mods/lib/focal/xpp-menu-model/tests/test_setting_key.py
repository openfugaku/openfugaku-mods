"""Host check of FM_XppStock_settingKey (setting_key_check.c): each function button's own setting, whichever button
was pressed last while shooting, and each large indicator's, whichever row stock last had open."""
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
MODS = LIB.parents[2]
ROOT = MODS.parents[1]

INCLUDES = (
    HostHeader("xpp_menu_header.h", """
        #ifndef XPP_MENU_HEADER_H
        #define XPP_MENU_HEADER_H
        #define XPP_TEXT_TAG 0xfe000000u
        #define XPP_TEXT_TAG_MASK 0xff000000u
        struct xpp_menu_head { unsigned int unused; };
        #endif
    """),
    HostHeader("xpp_menu_layout.h", """
        #include "xpp_menu_header.h"
        #define XPP_FN_PROPERTY 0x1ccu
        #define XPP_FN_PROPERTIES 8u
        extern volatile unsigned char check_fn_index;
        #define XPP_UI_INFO_FN_INDEX (&check_fn_index)
        extern volatile unsigned char ui_info[];
        #define XPP_MENU_ROW_END 0x7ffffffeu
        struct menu_table {
            unsigned int property, rows_per_page, parent, id;
            const struct menu_row *rows;
            const struct menu_resource *resources;
        };
    """),
    LIB,
    LIB / "include",
    MODS / "lib/menu/xpp/include",
    MODS / "lib/menu/rows-xpp/include",
    MODS / "lib/menu-tree/include",
    MODS / "lib/menu-kind/include",
    MODS / "lib/actions/include",
    MODS / "lib/menu/include",
    MODS / "lib/stock-menu/include",
    MODS / "lib/focal/components/include",
    MODS / "lib/focal/ui/include",
    MODS / "lib/focal/motion/include",
    MODS / "lib/focal/layer-layout/include",
    MODS / "lib/focal/display-list/include",
    MODS / "lib/focal/layer/include",
    MODS / "lib/rect/include",
    MODS / "lib/gpu/include",
    MODS / "lib/screen/include",
    MODS / MODS / "lib/focal/gl-renderer/include",
    MODS / "lib/focal/geometry/include",
    MODS / "lib/glyphs/include",
    MODS / "lib/vectors/include",
    MODS / "lib/icons/include",
    MODS / "lib/clay/include",
    ROOT / "repos/clay",
)


@pytest.mark.parametrize("body", ("xt20-211", "xt2-441", "xe3-132"))
def test_each_function_button_reads_its_own_setting(body):
    flags = ("-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-int-to-pointer-cast", "-Wno-pointer-to-int-cast",
             "-Wno-attributes", "-ffunction-sections", "-include", str(MODS / f"targets/{body}.h"))
    check = HostObject(LIB / "tests/setting_key_check.c", flags, INCLUDES, optional_warnings=False)
    executable = HostBuilder(ROOT, cc="cc").build_check(
        HostLink(f"xpp-menu-model-setting-key-{body}", (check,), libraries=("-Wl,-dead_strip",)))
    subprocess.run([executable], check=True, timeout=10)
