"""The menu body follows the selected libraries, including standalone projection."""
from pathlib import Path
import shlex
import subprocess

import pytest

from decomp.tools import mod, mod_sd_card_a7, mod_xpp
from decomp.tools.mod_ninja_assets import register_assets, register_materialization
from decomp.tools.ninja_graph import NinjaWorkspace
from tools.ctest.ninja import HostBuilder, HostLink, HostObject


TREE = Path(__file__).resolve().parents[1]


def test_firmware_builds_use_generated_selection():
    library = mod.load_lib("menu-tree")
    for architecture in ("arm32", "aarch64"):
        assert "-DFM_MENU_BUILD_SELECTION" in shlex.split(mod.architecture_flags(library, architecture))
    xpp = mod_sd_card_a7.resolve_libraries(mod_xpp.BODY, [{"libs": ["menu-tree"]}], "xt20-211")
    assert "-DFM_MENU_BUILD_SELECTION" in xpp["menu-tree"]["compile_flags"]


@pytest.mark.parametrize("providers, body, names", [
    ([], 0, 0),
    (["lib-features"], 0, 0),
    (["lib-menu-provider-stock"], 1, 0),
    (["lib-menu-provider-stock", "lib-menu-provider-stock/exr2"], 1, 1),
    (["lib-menu-provider-stock/xpp", "lib-features"], 1, 1),
    (["lib-menu-provider-stock/xp4"], 1, 1),
    (["lib-stock-menu-tree"], 1, 0),
])
def test_menu_body_selection(tmp_path, providers, body, names):
    selection = ["lib-menu-tree", "lib-menu-tree/exr2", *providers]
    workspace = NinjaWorkspace(tmp_path / "build")
    with workspace.locked() as run:
        bundle = register_assets(run, workspace.directory / "generated", TREE, selection=selection)
        run.build(bundle.report, jobs=1)
        run.build(register_materialization(run, bundle), jobs=1)

    # Matching EXR II GCC reports a hosted C environment. Use the actual
    # library flags with a hosted compiler to catch mistaken host detection.
    library = mod.load_lib("menu-tree")
    flags = tuple(shlex.split(mod.architecture_flags(library, "arm32")))
    source = tmp_path / "selection.c"
    source.write_text('#include "fm_menu_selection.h"\n'
                      f'int main(void) {{ return FM_MENU_HAS_BODY != {body} || '
                      f"FM_MENU_HAS_FEATURES != {int('lib-features' in providers)} || "
                      f'FM_MENU_HAS_STOCK_NAMES != {names}; }}\n')
    obj = HostObject(source, flags, (TREE, bundle.directory))
    check = HostLink("menu-selection", (obj,))
    executable = HostBuilder(mod.ROOT).build_check(check)
    subprocess.run([executable], check=True, timeout=10)
