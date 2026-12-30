"""Host test: the stock calls a task start makes, in order, skipping a taken id."""
from pathlib import Path
import subprocess
import sys
import unittest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]

from decomp.tools import mod
from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject


@unittest.skipIf(sys.platform == "darwin", "relies on ELF undefined weak symbols")
class StockTaskStart(unittest.TestCase):
    def test_calls_follow_the_linked_names(self):
        target = HostHeader(*mod.library_target_header(
            mod.load_lib("stock-task"), {"first_task_id": "2", "last_task_id": "3", "task_core_mask": "1"}))
        requests = [
            HostLink(
                "stock-task-start",
                tuple(HostObject(path, ("-std=gnu11", "-Wall", "-Wextra", "-Werror"),
                                 (LIB / "tests", target), optional_warnings=False)
                      for path in (LIB / "arch/aarch64/stock_task.c", LIB / "tests/stock_task_host.c")),
                flags=("-no-pie",),
            )
        ]
        for executable in HostBuilder(ROOT).build_checks(requests):
            if isinstance(executable, Exception):
                raise executable
            subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    unittest.main()
