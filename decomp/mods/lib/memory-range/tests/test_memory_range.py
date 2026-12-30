"""Host checks for the shared checked memory-range helpers."""
from pathlib import Path
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[5]
LIB = Path(__file__).resolve().parents[1]

from tools.ctest.ninja import HostBuilder, HostLink, HostObject


FLAGS = ("-std=c11", "-Wall", "-Wextra", "-Werror", "-fPIC")


class MemoryRangeTests(unittest.TestCase):
    def test_checked_ranges_and_overlap(self):
        include = ((LIB / "include").relative_to(ROOT),)
        objects = (
            HostObject((LIB / "tests/memory_range_check.c").relative_to(ROOT), FLAGS,
                       include, optional_warnings=False),
            HostObject((LIB / "memory_range.c").relative_to(ROOT),
                       (*FLAGS, "-DMEMORY_RANGE_TEST"), include, optional_warnings=False),
        )
        executable = HostBuilder(ROOT, cc="cc").build_check(
            HostLink("memory-range", objects))
        subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    unittest.main()
