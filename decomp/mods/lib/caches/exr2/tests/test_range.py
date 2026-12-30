"""The EXR II cache provider covers exactly the touched 32-byte lines."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject


ROOT = Path(__file__).resolve().parents[6]
LIB = Path(__file__).resolve().parents[1]
FLAGS = ("-std=c99", "-Wall", "-Wextra", "-Werror")
SOURCES = (LIB / "provider.c", LIB / "tests/range_check.c")


def test_provider_ranges_and_alias_handoffs():
    objects = tuple(HostObject(source.relative_to(ROOT), FLAGS) for source in SOURCES)
    executable = HostBuilder(ROOT).build_check(HostLink("caches-range-check", objects))
    subprocess.run([str(executable)], check=True, timeout=5)
