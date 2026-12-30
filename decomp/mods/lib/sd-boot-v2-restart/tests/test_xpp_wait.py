"""The native worker waits for stock SD quiet before and after loader verification."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

TESTS = Path(__file__).resolve().parent
LIBS = TESTS.parents[1]
ROOT = LIBS.parents[2]


def test_xpp_restart_waits_without_relaxing_the_shutdown_gate():
    includes = (LIBS / "sd-boot-v2-documents/tests/include", *(
        LIBS / name / "include" for name in (
            "sd-boot-v2-restart/xpp", "cardio", "checksum", "json", "sd-boot-v2-documents",
            "sd-boot-v2-stage2-record", "sd-boot-v2-store", "xpp-cache-va",
        )
    ))
    sources = (
        TESTS / "xpp_wait.c",
        LIBS / "sd-boot-v2-restart/xpp/restart.c",
        LIBS / "sd-boot-v2-stage2-record/stage2_record.c",
        LIBS / "checksum/crc32.c",
    )
    flags = ("-std=gnu11", "-Wall", "-Wextra", "-Werror")
    objects = tuple(HostObject(source.relative_to(ROOT), flags, includes,
                               optional_warnings=False) for source in sources)
    executable = HostBuilder(ROOT).build_check(HostLink("xpp-restart-wait", objects))
    subprocess.run([str(executable)], check=True, timeout=5)
