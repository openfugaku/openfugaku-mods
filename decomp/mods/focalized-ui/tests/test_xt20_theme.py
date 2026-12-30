"""The retained X-T20 theme keeps its exact palette and layout metrics."""
from pathlib import Path
import subprocess
import sys

from tools.ctest.ninja import HostBuilder, HostLink, HostObject


ROOT = Path(__file__).resolve().parents[4]


def _run(tmp_path, name, sources, includes=()):
    lib = ROOT / "decomp/mods/lib"
    includes = tuple(lib / relative for relative in (
        "focal/components/include", "focal/ui/include", "focal/layer-layout/include",
        "focal/display-list/include", "focal/layer/include", "focal/motion/include",
        "focal-host/include",
        "focal/gl-renderer/include", "gpu/include", "screen/include", "rect/include", "glyphs/include", "vectors/include",
        "icons/include", "clay/include", *includes)) + (ROOT / "repos/clay",)
    flags = ("-DFM_XPP_NATIVE_FOCAL_MENU=1", "-std=gnu99", "-Wall", "-Wextra", "-Werror", "-Wno-missing-braces",
             "-Wno-missing-field-initializers", "-ffunction-sections", "-fdata-sections")
    linker = "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections"
    executable = HostBuilder(ROOT, build_root=tmp_path).build_check(HostLink(
        name, tuple(HostObject(source, flags, includes) for source in sources), libraries=(linker,)))
    result = subprocess.run([str(executable)], capture_output=True, text=True, timeout=5)
    assert result.returncode == 0, result.stdout + result.stderr
    return result.stdout


def test_immutable_theme_matches_the_prepared_theme(tmp_path):
    here, components = Path(__file__), ROOT / "decomp/mods/lib/focal/components"
    assert "matches the complete prepared theme" in _run(
        tmp_path, "xt20-immutable-theme", (here.with_name("xt20_theme_check.c"), components / "theme.c"))


def test_looks_over_the_base_theme(tmp_path):
    here, components = Path(__file__), ROOT / "decomp/mods/lib/focal/components"
    ui = ROOT / "decomp/mods/focalized-ui"
    assert "looks match" in _run(
        tmp_path, "xt20-looks", (here.with_name("xt20_look_check.c"), ui / "look.c", ui / "look_build.c",
                                 ui / "appearance_colors.c",
                                 components / "theme.c", components / "look.c"),
        ("fujimod-setup-page/include", "settings/include", "json/include", "event/include", "work/include"))
