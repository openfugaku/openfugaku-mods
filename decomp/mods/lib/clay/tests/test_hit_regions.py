"""Clay emits hit and focus regions for flagged elements, after their clip and rectangle."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject
from tools.focalized_ui.host_recipes import clay_include_dirs

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]


def test_hit_and_focus_regions_follow_their_element():
    source = LIB / "tests/hit_regions_check.c"
    flags = ("-std=c99", "-Wall", "-Wno-missing-braces", "-Wno-unused-variable")
    obj = HostObject(source, flags, clay_include_dirs(ROOT))
    output = HostBuilder(ROOT).build_check(HostLink("clay-hit-regions", (obj,)))
    subprocess.run([output], check=True, timeout=5)
