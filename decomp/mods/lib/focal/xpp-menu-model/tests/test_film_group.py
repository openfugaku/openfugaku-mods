"""Host checks of row values in lib/focal/xpp-menu-model, built with the target facts of every X-Processor 4 body the
Focal page serves: FILM SIMULATION's with a film that has filters (film_group_check.c), and a setting whose stored
choice stock's getter answers only while stock's menu is open (stored_choice_check.c), the film badge of a custom
setting's slot (custom_film_check.c), and the names of the fields of a group (field_names_check.c)."""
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
    # The layout of lib/menu's generated header, with table words wide enough for a host pointer.
    HostHeader("xpp_menu_lists.h", """
        #include <stdint.h>
        struct menu_row { unsigned int key; uintptr_t child; };
        struct menu_resource { unsigned int words[12]; };
        struct menu_table {
            unsigned short index;
            unsigned char kind, flags;
            unsigned short property, reserved;
            unsigned int rows_per_page, zero;
            uintptr_t parent;
            const struct menu_row *rows;
            const struct menu_resource *resources;
            unsigned int id;
        };
        #define XPP_MENU_ROW_END 0x7ffffffeu
        extern volatile unsigned char check_fn_index;
        #define XPP_UI_INFO_FN_INDEX (&check_fn_index)
    """),
    HostHeader("focal_components.h", '#include "focal_list_page.h"'),
    HostHeader("xpp_menu_header.h", ""),
    LIB / "include",
    MODS / "lib/menu/xpp/include",
    MODS / "lib/focal/stock-text/include",
    MODS / "lib/focal/components/include",
)
BODIES = ("xt3-511", "xt4-212", "xe4-201", "xs10-311")
# GRAIN EFFECT's badges: STRONG with LARGE and SMALL, then WEAK with both. The ids are the firmware's icon name routine's
# for ICO_VALS_GRAIN_S_L, _S_S, _W_L and _W_S; the X-S10's stock list also asked for each of the four in the emulator.
# The X-T3's GRAIN EFFECT is one list.
GRAIN_BADGES = {
    "xt4-212": "{{0xff000659,0xff00065a},{0xff00065b,0xff00065c}}",
    "xe4-201": "{{0xff000677,0xff000678},{0xff000679,0xff00067a}}",
    "xs10-311": "{{0xff0006a5,0xff0006a6},{0xff0006a7,0xff0006a8}}",
}


def facts(body):
    target = json.loads((MODS / f"targets/{body}.json").read_text())
    if "header" in target:
        return ("-include", str(ROOT / target["header"]))
    values = {name: ",".join(value) if isinstance(value, list) else str(value)
              for name, value in target["defines"].items() if name.startswith(("FOCAL", "XPP_BACKUP_GET"))}
    return tuple(f"-D{name}={value}" for name, value in values.items()
                 if re.fullmatch(r"0x[0-9a-fA-F]+(,0x[0-9a-fA-F]+)*", value))


@pytest.mark.parametrize("check", ("film_group", "stored_choice", "custom_film", "field_names"))
@pytest.mark.parametrize("body", BODIES)
def test_row_value(body, check):
    flags = ("-std=gnu11", "-Wall", "-Wextra", "-Wno-int-to-pointer-cast", "-Wno-attributes", "-Wno-sign-compare",
             "-ffunction-sections", "-fdata-sections", *facts(body))
    if check == "field_names" and body in GRAIN_BADGES:
        flags += (f"-DGRAIN_BADGES={GRAIN_BADGES[body]}",)
    objects = [HostObject(source, flags, INCLUDES, optional_warnings=False)
               for source in (LIB / "model.c", LIB / "xt3_menu_model.c", LIB / "placeholder.c",
                              LIB / "stock_string.c", LIB / f"tests/{check}_check.c")]
    executable = HostBuilder(ROOT, cc="cc").build_check(
        HostLink(f"xpp-menu-model-{check}-{body}", objects, libraries=("-Wl,-dead_strip",)))
    subprocess.run([executable], check=True, timeout=10)
