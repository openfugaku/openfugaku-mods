"""Host checks for bounded polls."""
from pathlib import Path
import subprocess

import pytest

LIBRARY = Path(__file__).resolve().parents[1]
LIBS = LIBRARY.parent
ROOT = LIBRARY.parents[3]
TESTS = LIBRARY / "tests"

FLAGS = ("-std=gnu11", "-Wall", "-Wextra", "-Werror", "-pthread", "-DX70_SHARED=")
INCLUDES = (LIBRARY / "include", LIBS / "work/include", LIBS / "event/include",
            LIBS / "critical-sections/include", LIBS / "timer-clock/include",
            LIBS / "lifetime/include", ROOT / "decomp/mods/include", TESTS)


@pytest.fixture(scope="module")
def poll_binary(tmp_path_factory):
    out = tmp_path_factory.mktemp("poll")
    binary = out / "poll-check"
    command = ["cc", *FLAGS]
    for include in INCLUDES:
        command += ["-I", str(include)]
    command += [str(LIBRARY / "poll.c"), str(TESTS / "poll_check.c"), "-o", str(binary)]
    subprocess.run(command, check=True)
    return binary


@pytest.mark.parametrize("scenario", [
    "done", "deadline", "cancel", "teardown", "failure", "race", "race-reschedule",
])
def test_poll(poll_binary, scenario):
    subprocess.run([str(poll_binary), scenario], check=True)
