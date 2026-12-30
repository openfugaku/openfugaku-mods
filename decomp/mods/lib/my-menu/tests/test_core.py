"""Host coverage with real declarations and the menu tree's fake body."""
from pathlib import Path
import subprocess

from decomp.mods.lib.actions import fm_declarations as declarations
from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

LIBRARY = Path(__file__).resolve().parents[1]
LIBRARIES = LIBRARY.parent
ROOT = LIBRARY.parents[3]

INCLUDE_DIRS = (
    LIBRARY / "include",
    LIBRARIES.parent / "include",
    *(LIBRARIES / name / "include" for name in (
        "menu-kind",
        "actions", "menu-tree", "settings",
        "cardio", "safe-files", "json", "event", "menu", "stock-menu", "my-menu-slots",
    )),
    LIBRARIES / "menu-tree/tests",
)
SOURCES = (
    *(LIBRARY / f"{name}.c" for name in ("model", "document", "identity", "rows")),
    LIBRARY / "tests/core.c",
    *(LIBRARIES / "menu-tree" / name for name in (
        "fm_menu.c", "fm_mod_menu.c", "fm_declared_menus.c",
        "tests/fake_providers.c", "tests/conformance.c",
    )),
    LIBRARIES / "menu-tree/fm_stock_names.c",
    LIBRARIES / "actions/tests/host/registered_actions.c",
    LIBRARIES / "actions/fm_menu_revision.c",
    LIBRARIES / "json/json.c",
)
FLAGS = ("-std=c11", "-Wall", "-Wextra", "-Werror", "-Os", "-DFM_SETTINGS_NAMED_DOCUMENTS")


def headers(tmp_path, variant):
    sources = {"my-menu": LIBRARY / "runtime.c"}
    lens = tmp_path / "lens.c"
    lens.write_text('FM_MENU(lens, PAGE("LENS", INFO(focal, "FOCAL", Lens_text)), INTERFACE);')
    if variant != "removed":
        sources["lens" if variant == "baseline" else "variant-lens"] = lens
    flags = tuple(f"-I{path}" for path in INCLUDE_DIRS)
    result = declarations.read(
        sources, sources_of=lambda name, **_: ([], [sources[name]]),
        compile_context={
            str(path.resolve()): declarations.default_argv(path, flags) for path in sources.values()
        },
    )
    paths = {node.path: node.number for node in result.nodes}
    return (
        HostHeader("fm_menu_declarations.h", declarations.menu_header(result)),
        HostHeader("fm_action_declarations.h", declarations.action_header(result)),
    ), paths


def test_reordered_and_removed_declarations_and_target_limits(tmp_path):
    lens_ids = []
    for variant, limits in (
        ("baseline", ()), ("reordered", ()), ("removed", ()),
        ("small", ("-DFM_MY_MENU_PROFILES=2", "-DFM_MY_MENU_ENTRIES=4")),
    ):
        generated, paths = headers(tmp_path, variant)
        if "lens" in paths:
            lens_ids.append(paths["lens"])
        includes = (*generated, *INCLUDE_DIRS)
        objects = tuple(
            HostObject(source, (*FLAGS, *limits), includes, optional_warnings=False)
            for source in SOURCES
        )
        check = HostLink(f"my-menu-{variant}", objects)
        executable = HostBuilder(ROOT, cc="cc").build_check(check)
        result = subprocess.run([executable], check=True, capture_output=True, text=True, timeout=10)
        print(variant, result.stdout.rstrip())
    assert lens_ids[0] != lens_ids[1]
    assert lens_ids[1] == lens_ids[2]
