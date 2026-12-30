"""Host tests for the HIGHLIGHT stock-choice callbacks."""
import os
from pathlib import Path
import subprocess
import importlib.util

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject
from decomp.mods.lib.resources import menu_abi_inputs

XPP = Path(__file__).resolve().parents[1]
MODS = XPP.parents[3]
DECOMP = MODS.parent
ROOT = DECOMP.parent
HELPER = XPP / "tests/selection_probe"


@pytest.fixture(scope="module")
def executable(tmp_path_factory):
    # lib/menu/xpp-layout generates the target's menu header for every mod build;
    # this host probe uses the same declarations without a firmware build.
    layout = tmp_path_factory.mktemp("highlight-selection-layout")
    spec = importlib.util.spec_from_file_location(
        "xpp_layout_generate", MODS / "lib/menu/xpp-layout/generate.py")
    generate = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generate)
    try:
        generate.generate(layout, "xt20-211")
    except (OSError, KeyError) as error:
        pytest.skip(str(error))
    include_dirs = [
        HELPER,
        layout,
        MODS / "include",
        MODS / "lib/resources/include",
        MODS / "lib/resources/qfn-types-xpp/include",
        MODS / "lib/menu/include",
        MODS / "lib/menu-kind/include",
        menu_abi_inputs.request("x70-110"),
        menu_abi_inputs.INCLUDE,
        MODS / "lib/menu/xpp/include",
        MODS / "lib/menu-stock-choices/include",
        MODS / "lib/event/include",
        MODS / "lib/metering/xpp/include",
        MODS / "lib/metering/history/include",
        MODS / "lib/settings/include",
        MODS / "lib/xpp-settings/include",
        MODS / "lib/queue-tags/include",
        MODS / "lib/metering/include",
    ]
    flags = ("-std=c11", "-include", str(MODS / "targets/xt20-211.h"), "-Wall", "-Wextra",
             "-Werror", "-fsanitize=address,undefined")
    objects = tuple(HostObject(source.relative_to(ROOT), flags, tuple(include_dirs),
                               optional_warnings=False)
                    for source in (HELPER / "probe.c", XPP / "bank_restore.c"))
    output = HostBuilder(ROOT).build_check(HostLink(
        "highlight-selection-probe", objects, flags=("-fsanitize=address,undefined",)))
    return output


@pytest.mark.parametrize("case", ["registration", "callbacks", "custom-restore", "enrollment-failure"])
def test_stock_choice_selection(executable, case):
    environment = dict(os.environ, ASAN_OPTIONS="detect_leaks=0")
    subprocess.run([str(executable), case], check=True, env=environment)
