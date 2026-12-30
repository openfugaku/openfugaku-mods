"""Host checks for work merging, requeue, phase gating, cancellation and teardown."""
from pathlib import Path
import subprocess

import pytest

LIBRARY = Path(__file__).resolve().parents[1]
LIBS = LIBRARY.parent
ROOT = LIBRARY.parents[3]
TESTS = LIBRARY / "tests"

FLAGS = ("-std=gnu11", "-Wall", "-Wextra", "-Werror", "-pthread", "-DFM_WORK_HOST_TEST",
         "-DX70_SHARED=")
INCLUDES = (LIBRARY / "include", LIBS / "event/include",
            LIBS / "critical-sections/include", LIBS / "memory/include",
            LIBS / "timer-clock/include", ROOT / "decomp/mods/include", TESTS)


@pytest.fixture(scope="module")
def work_binary(tmp_path_factory):
    out = tmp_path_factory.mktemp("work")
    binary = out / "work-check"
    command = ["cc", *FLAGS]
    for include in INCLUDES:
        command += ["-I", str(include)]
    command += [str(LIBRARY / "work.c"), str(TESTS / "fake.c"), str(TESTS / "check.c"),
                "-o", str(binary)]
    subprocess.run(command, check=True)
    return binary


@pytest.mark.parametrize("scenario", [
    "merge", "distinct", "requeue", "cancel", "deadlines", "phase",
    "start-failure", "stop-failure", "quiesce", "teardown", "drain-refused",
])
def test_work_scheduler(work_binary, scenario):
    subprocess.run([str(work_binary), scenario], check=True)
