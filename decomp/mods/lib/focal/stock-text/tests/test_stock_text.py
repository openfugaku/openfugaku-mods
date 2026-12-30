"""Bounded stock text conversion shared by X-T20 descriptions and XPP labels."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject


ROOT = Path(__file__).resolve().parents[6]


def test_shared_stock_text_preserves_labels_and_description_lines(tmp_path):
    lib = ROOT / "decomp/mods/lib"
    includes = (lib / "focal/stock-text/include",)
    flags = ("-std=gnu99", "-Wall", "-Wextra", "-Werror", "-Wno-missing-braces",
             "-Wno-missing-field-initializers")
    sources = (Path(__file__).with_name("stock_text_check.c"),
               lib / "focal/stock-text/text.c")
    executable = HostBuilder(ROOT, build_root=tmp_path).build_check(HostLink(
        "shared-stock-text", tuple(HostObject(source, flags, includes) for source in sources)))
    result = subprocess.run([str(executable)], capture_output=True, text=True, timeout=5)
    assert result.returncode == 0, result.stdout + result.stderr
    assert "preserves glyph policy and line boundaries" in result.stdout
