"""Host state-machine witnesses with synthetic stock hook sequences."""
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[4]


@pytest.fixture(scope="module")
def schedule_check(tmp_path_factory):
    flags = ("-std=c99", "-Wall", "-Wextra", "-Werror")
    sources = (LIB / "schedule.c", LIB / "tests/schedule_check.c")
    check = HostLink("live-schedule", tuple(HostObject(path, flags, (LIB / "include",))
                                           for path in sources))
    return HostBuilder(ROOT, build_root=tmp_path_factory.mktemp("live-schedule")).build_check(check)


@pytest.mark.parametrize("scenario", range(22), ids=[
    "four-slot-plain-rec", "three-slot-slow-menu", "repeated-base",
    "gaps-capture-mode-exits", "neutral-publication-and-lut-switch", "counter-wrap",
    "ring-read-windows", "native-publication-and-hard-exit",
    "one-rejected-frame", "three-rejected-frames", "four-rejected-frames",
    "five-slot-late-completion-with-pending-plane",
    "three-plane-picker-waits-for-extra-plane-retirement",
    "six-plane-delayed-cadence-with-jitter",
    "six-plane-delayed-result-during-topology-changes",
    "late-binding-burst",
    "rebind-claims-and-refusals",
    "af-ring-growth-keeps-copy-margin",
    "late-starts-are-dropped",
    "five-slot-plain-rec",
    "seven-slot-plain-rec",
    "every-ring-length-keeps-the-copy-margin",
])
def test_schedule(schedule_check, scenario):
    subprocess.run([str(schedule_check), str(scenario)], check=True, timeout=5)
