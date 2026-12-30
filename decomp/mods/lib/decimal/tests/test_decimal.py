"""Host checks for the shared decimal formatter."""
from pathlib import Path
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[5]
LIB = Path(__file__).resolve().parents[1]

from tools.ctest.ninja import HostBuilder, HostLink, HostObject


FLAGS = ("-std=c11", "-Wall", "-Wextra", "-Werror", "-fPIC")


class DecimalTests(unittest.TestCase):
    def test_writes_terminated_decimal(self):
        source = Path(__file__).with_name("decimal_check.c")
        objects = (
            HostObject(source.relative_to(ROOT), FLAGS,
                       ((LIB / "include").relative_to(ROOT),), optional_warnings=False),
            HostObject((LIB / "decimal.c").relative_to(ROOT), FLAGS,
                       ((LIB / "include").relative_to(ROOT),), optional_warnings=False),
        )
        executable = HostBuilder(ROOT, cc="cc").build_check(
            HostLink("decimal", objects))
        subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    unittest.main()
