"""Stage 3 fills a boot-file directory; mods find each file by path."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject


ROOT = Path(__file__).resolve().parents[5]
LIB = Path(__file__).resolve().parents[1]
FLAGS = ("-std=gnu99", "-Wall", "-Wextra", "-Werror")
INCLUDES = ((LIB / "include").relative_to(ROOT),)


def test_load_and_lookup():
    sources = (LIB / "load.c", LIB / "tests/load_check.c", LIB / "lookup.c")
    objects = tuple(HostObject(source.relative_to(ROOT), FLAGS, INCLUDES) for source in sources)
    executable = HostBuilder(ROOT).build_check(HostLink("boot-files-check", objects))
    subprocess.run([str(executable)], check=True, timeout=5)
