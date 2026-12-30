"""SD store wait drains callbacks and retains its bounded cancellation path."""
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]

@pytest.fixture(scope="module", params=["exr2", "xpp"])
def executable(request):
    includes = (LIB / "tests/host", LIB.parent / "cardio/include", LIB.parent / "tasks/include")
    flags = ("-std=c11", "-Wall", "-Wextra", "-Werror")
    if request.param == "xpp":
        flags += ("-DXPP_TARGET=1",)
    obj = HostObject(LIB / "tests/host/poll.c", flags, includes, optional_warnings=False)
    return HostBuilder(ROOT, cc="cc").build_check(HostLink(f"sd-card-store-poll-{request.param}", (obj,)))


@pytest.mark.parametrize('scenario', range(4))
def test_deferred_job_status(executable, scenario):
    subprocess.run([str(executable), str(scenario)], check=True, timeout=5)
