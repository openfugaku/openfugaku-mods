"""Host check of row rules in lib/focal/xpp-menu-model (menu_rows_check.c): COMMANDER SETTING, CH SETTING and LED
LIGHT SETTING show a value only while a flash unit is in use, and a hidden lib/menu row leaves the list."""
import json
from pathlib import Path
import re
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
MODS = LIB.parents[2]
ROOT = MODS.parents[1]

INCLUDES = (
    HostHeader("xpp_menu_lists.h", """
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
    """),
    HostHeader("focal_components.h", '#include "focal_list_page.h"'),
    HostHeader("xpp_menu_header.h", ""),
    LIB,
    LIB / "include",
    MODS / "lib/menu/xpp/include",
    MODS / "lib/menu-kind/include",
    MODS / "lib/focal/stock-text/include",
    MODS / "lib/focal/components/include",
)
# Read from each body's stock row-value reader: X-T3 5.11 0x0340835c, X-S10 3.11 0x03943230.
STOCK = {
    "xt3-511": dict(STATE=0x24, COMMANDER=0x5cb, CHANNEL=0x601, LED=0x603),
    "xs10-311": dict(STATE=0x28, COMMANDER=0x77b, CHANNEL=0x7b1, LED=0x7b3),
}


def facts(body):
    target = json.loads((MODS / f"targets/{body}.json").read_text())
    if "header" in target:
        return ("-include", str(ROOT / target["header"]))
    return tuple(f"-D{name}={value}" for name, value in target["defines"].items()
                 if name.startswith("FOCAL") and re.fullmatch(r"0x[0-9a-fA-F]+", str(value)))


@pytest.mark.parametrize("body", STOCK)
def test_flash_values_and_hidden_rows_follow_stock(body):
    flags = ("-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-int-to-pointer-cast", "-Wno-attributes",
             "-ffunction-sections",
             *facts(body), *(f"-DCHECK_{name}={value:#x}" for name, value in STOCK[body].items()))
    check = HostObject(LIB / "tests/menu_rows_check.c", flags, INCLUDES, optional_warnings=False)
    executable = HostBuilder(ROOT, cc="cc").build_check(
        HostLink(f"xpp-menu-model-rows-{body}", (check,), libraries=("-Wl,-dead_strip",)))
    subprocess.run([executable], check=True, timeout=10)
