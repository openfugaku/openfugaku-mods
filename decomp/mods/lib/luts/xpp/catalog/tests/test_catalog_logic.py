"""Host check of the LUT catalog's pure parts (names, order, .cube, document).

The check is decomp/mods/lib/luts/xpp/catalog/tests/catalog_logic_check.c; the
card scan and the film schema codec run only in the native test.
"""
from pathlib import Path
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[7]

from tools.ctest.ninja import HostBuilder
from tools.ctest.run import load_checks

CATALOG = Path(__file__).resolve().parents[1]


@pytest.mark.focalized_ui_cpu_seconds(30)
def test_catalog_logic():
    checks = load_checks(ROOT, [CATALOG / "tests/c-tests.json"])
    check = next(check for check in checks if check.name == "catalog_logic")
    program = HostBuilder(ROOT).build_check(check)
    result = subprocess.run([str(program)], capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stdout + result.stderr
    assert result.stdout == "catalog logic passed\n"
