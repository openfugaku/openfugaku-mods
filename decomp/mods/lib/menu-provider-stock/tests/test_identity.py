"""The X70 stock identity provider over the stock provider's page places.

Uses the build's own declaration reader on a small tree shaped like MY MENU,
so the checks cover the portable stock references, a named mod page, and MY
MENU's exclusion of its own page, group and computed rows.
"""
from pathlib import Path
import importlib.util
import json
import subprocess
import sys

import pytest

from decomp.mods.lib.actions import fm_declarations as declarations
from decomp.mods.lib.resources import menu_abi_inputs
from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

HERE = Path(__file__).resolve().parent
LIB = HERE.parents[1]
ROOT = LIB.parents[2]
TREE = HERE / "identity_tree.c"

FLAGS = ("-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-Os", "-DFM_MENU_HAS_STOCK_NAMES=1")
SOURCES = (
    LIB / "my-menu/identity.c",
    LIB / "my-menu/model.c",
    LIB / "menu-tree/fm_stock_names.c",
    LIB / "menu-provider-stock/exr2/identity.c",
    LIB / "menu-provider-stock/fm_stock_menu.c",
    LIB / "menu-tree/fm_menu.c",
    LIB / "menu-tree/fm_mod_menu.c",
    LIB / "menu-tree/fm_declared_menus.c",
    LIB / "menu-tree/exr2/fm_projection.c",
    LIB / "menu/arch/arm32/feature_hidden.c",
    LIB / "actions/fm_menu_revision.c",
    LIB / "actions/tests/host/registered_actions.c",
    LIB / "menu/rows/row_bounds.c",
    LIB / "menu/rows/tests/generations.c",
    HERE / "identity_check.c",
)


def _include_dirs():
    return (LIB.parent / "include", ROOT / "repos/utest.h", *menu_abi_inputs.includes("x70-110"),
            *(LIB / name / "include" for name in (
                "my-menu", "menu-tree", "menu-provider-stock", "menu-tree/exr2", "stock-menu",
                "actions", "menu", "menu-kind", "menu/rows", "resources", "stock-resources",
                "json", "event", "settings",
            )))


def _declarations():
    flags = tuple(f"-I{path}" for path in _include_dirs())
    result = declarations.read(
        {"identity-tree": TREE},
        sources_of=lambda name, **_: ([], [TREE]),
        compile_context={str(TREE.resolve()): declarations.default_argv(TREE, flags)},
    )
    return (HostHeader("fm_menu_declarations.h", declarations.menu_header(result)),
            HostHeader("fm_action_declarations.h", declarations.action_header(result)))


def _identity_header(tmp_path):
    """Run the target-aware generator the build runs, for x70-110."""
    script = LIB / "menu-provider-stock/exr2/generate.py"
    sidecar = script.with_name("ctest_generators.py")
    plan_spec = importlib.util.spec_from_file_location("exr2_generator_plan", sidecar)
    plan_module = importlib.util.module_from_spec(plan_spec)
    plan_spec.loader.exec_module(plan_module)
    outputs, _ = plan_module.plan(script, "x70-110")
    from tools import firmware_registry
    entry = firmware_registry.load("x70-110")
    out = tmp_path / "identity"
    out.mkdir()
    target = tmp_path / "target.json"
    target.write_text(json.dumps({"firmware": "x70-110",
                                  "firmware_sha256": entry["source"]["sha256"]}))
    subprocess.run([sys.executable, str(script), "--out", str(out), "--target", str(target),
                    "--inputs", str(tmp_path / "inputs.json")],
                   check=True, capture_output=True, text=True)
    assert sorted(path.name for path in out.iterdir()) == sorted(outputs)
    return out


@pytest.mark.cpu_slots(1)
def test_stock_names_resolve_both_ways_and_exclude_my_menu(tmp_path):
    generated = _declarations()
    identity = _identity_header(tmp_path)
    includes = (identity, *generated, *_include_dirs())
    objects = tuple(HostObject(source, FLAGS, includes, optional_warnings=False)
                    for source in SOURCES)
    executable = HostBuilder(ROOT, cc="cc").build_check(HostLink("stock-identity", objects))
    result = subprocess.run([executable], check=True, capture_output=True, text=True, timeout=60)
    assert "FAILED" not in result.stdout + result.stderr, result.stdout + result.stderr
