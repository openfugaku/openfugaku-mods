"""Clay's layer extension stamps every render command with its layer."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject
from tools.focalized_ui.host_recipes import clay_include_dirs

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]


def test_render_commands_carry_their_nearest_layer():
    source = LIB / "tests/layers_check.c"
    flags = ("-std=c99", "-Wall", "-Wno-missing-braces", "-Wno-unused-variable")
    obj = HostObject(source, flags, clay_include_dirs(ROOT))
    output = HostBuilder(ROOT).build_check(HostLink("clay-layers", (obj,)))
    subprocess.run([output], check=True, timeout=5)
