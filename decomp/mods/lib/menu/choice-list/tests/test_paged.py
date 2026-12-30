"""The choice lists over the real caption table of a small and a large window."""
import json
import subprocess

import pytest

from decomp.tools import mod
from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

LIB = mod.MODS / "lib"


def check_for(body):
    target = json.loads((mod.MODS / f"targets/{body}.json").read_text())
    text = LIB / "resources/xp5-text"
    name, header = mod.library_target_header(mod.load_lib("resources/xp5-text"), target)
    # The readiness byte is the only target address the provider reads here.
    header += """
#include <stdint.h>
extern volatile uint8_t text_ready;
#undef RESOURCES_XP5_TEXT_UILIB_TEXT_READY
#define RESOURCES_XP5_TEXT_UILIB_TEXT_READY ((uintptr_t)&text_ready)
"""
    # The text library holds its undo in the real lifetime registry.
    flags = ("-std=gnu11", "-DA7_CARD_TARGET", "-DFM_LIFETIME_HOST_TEST", "-Wall", "-Wextra", "-Werror")
    lifetime = LIB / "lifetime/tests/host/include"
    includes = (HostHeader(name, header), text / "include", lifetime, *(LIB / library / "include" for library in (
        "patching", "lifetime", "menu/choice-list", "menu/edit-shadow", "menu/xp5-registry", "menu/xp5-registry/choices",
        "menu/xp5-tree", "menu-row-order", "fujimod-page")))
    sources = (LIB / "menu/choice-list/tests/paged_lists.c", LIB / "menu/choice-list/arch/aarch64/list.c",
               LIB / "menu/edit-shadow/choices.c", LIB / "menu/xp5-tree/tree.c", LIB / "menu-row-order/menu_row_order.c",
               text / "text.c", LIB / "lifetime/lifetime.c")
    return HostBuilder(mod.MODS.parents[1]).build_check(HostLink(
        f"choice-list-paged-{body}",
        tuple(HostObject(path, flags, includes) for path in sources),
    ))


@pytest.fixture(scope="module")
def small():
    return check_for("xm5-130")


@pytest.mark.parametrize("mode", [
    "walk", "unload", "exact", "grows", "computed", "retry", "too-many-rows", "too-many-options",
])
def test_sixteen_ids_reuse_captions_per_open_page(small, mode):
    subprocess.run([small, mode], check=True)


def test_a_window_that_holds_every_caption_publishes_them_once():
    subprocess.run([check_for("xe5-112"), "large"], check=True)
