"""Check the real adapter's card transaction with injected I/O outcomes."""

from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder
from tools.ctest.run import load_checks


def test_card_publication_and_rollback():
    directory = Path(__file__).resolve().parent
    root = directory.parents[6]
    check, = load_checks(root, [directory / "transaction-tests.json"])
    program = HostBuilder(root).build_check(check)
    result = subprocess.run([str(program)], capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stdout + result.stderr
    assert result.stdout == "LUT conversion transaction passed\n"
