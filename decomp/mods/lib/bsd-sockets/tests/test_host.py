"""Standard socket calls over a recording fake stock backend."""

import os
from pathlib import Path
import subprocess
import unittest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from tools.ctest.ninja import HostBuilder, HostLink, HostObject


def build_check() -> Path:
    flags = ("-std=c99", "-Wall", "-Wextra", "-Werror", "-DX70_BSD_TEST")
    includes = (LIB / "include", LIB / "private", LIB / "tests")
    sources = tuple(LIB / name for name in ("bsd_socket.c", "tests/fake_stock.c", "tests/check.c"))
    objects = tuple(HostObject(source, flags, includes, optional_warnings=False)
                    for source in sources)
    builder = HostBuilder(ROOT, cc=os.environ.get("CC", "cc"))
    return builder.build_check(HostLink("bsd-sockets-host", objects))


class HostCheck(unittest.TestCase):
    def test_bsd_socket_layer_against_fake_stock(self):
        subprocess.run([build_check()], check=True, timeout=10)
