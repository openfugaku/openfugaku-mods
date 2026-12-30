"""Host tests for setup update jobs against OTA client and store doubles."""

from pathlib import Path
import subprocess
import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject


LIBRARY = Path(__file__).resolve().parents[1]
MODS = LIBRARY.parents[1]
ROOT = LIBRARY.parents[3]
SOURCES = ("state.c", "build.c", "text.c", "updates/clock.c", "updates/update.c",
           "tests/update_host.c")


@pytest.mark.parametrize("batch", [False, True])
def test_update_jobs_publish_state(batch):
    includes = (
        LIBRARY / "tests/include",
        MODS / "lib/sd-boot-v2-documents/tests/include",
        LIBRARY / "include",
        LIBRARY / "updates/include",
        LIBRARY,
        MODS / "include",
        MODS / "lib/restart/include",
        MODS / "lib/corehttp/include",
        MODS / "lib/net-platform/include",
        MODS / "lib/net-worker/include",
        MODS / "lib/stack-budget/include",
        MODS / "lib/nuttx-net/include",
        MODS / "lib/ota-client/include",
        MODS / "lib/sd-boot-v2-store/include",
        MODS / "lib/sd-boot-v2-documents/include",
        MODS / "lib/sd-boot-v2-documents/generated",
        MODS / "lib/settings/include", MODS / "lib/json/include",
    )
    flags = ("-std=c99", "-D_POSIX_C_SOURCE=200809L", "-Wall", "-Wextra", "-Werror",
             *(("-DXPP_CARDIO_OTA_BATCH=1",) if batch else ()))
    objects = tuple(HostObject((LIBRARY / source).relative_to(ROOT), flags, includes,
                               optional_warnings=False) for source in SOURCES)
    executable = HostBuilder(ROOT).build_check(
        HostLink("fujimod-setup-update-batch" if batch else "fujimod-setup-update", objects))
    subprocess.run([str(executable)], cwd=ROOT, check=True, timeout=10)
