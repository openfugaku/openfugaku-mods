"""The shared XP4 bindings backend keeps an owned press's release after the last binding is removed.

Builds xp4/bindings_xp4.c for the X-T30 2.01 key map with host stand-ins for lib/menu, lib/xpp-settings and the
generated binding catalog through the tools.ctest Ninja graph, then drives the key filter through one press:
deactivating the last binding while the press is held must not unregister the filter, the release is still consumed,
and only then is the filter removed.
"""
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
HOST = Path(__file__).resolve().parent / "host"

INCLUDES = (
    HOST,
    LIB / "include",
    LIB.parent / "actions/include",
    LIB.parent / "event/include",
    LIB.parents[1] / "include",
    LIB.parent / "input/include",
    LIB.parent / "json/include",
    LIB.parent / "settings/include",
    )

FLAGS = ("-std=c11", "-Wall", "-Wextra", "-Werror")


@pytest.mark.parametrize("target", ["XT4", "XT30"])
def test_shared_backend_compiles_for_each_target(target):
    source = HostObject(
        LIB / "xp4/bindings_xp4.c",
        FLAGS + (f"-DBINDINGS_XP4_TARGET_{target}=1",),
        INCLUDES,
        optional_warnings=False,
        )
    HostBuilder(ROOT).check_syntax(source)


def test_held_press_keeps_the_filter_until_release():
    objects = (
        HostObject(
            LIB / "xp4/bindings_xp4.c",
            FLAGS + ("-DBINDINGS_XP4_TARGET_XT30=1",),
            INCLUDES,
            optional_warnings=False,
            ),
        HostObject(LIB.parent / "json/json.c", FLAGS, INCLUDES, optional_warnings=False),
        HostObject(HOST / "xp4_press_driver.c", FLAGS, INCLUDES, optional_warnings=False),
        )
    executable = HostBuilder(ROOT).build_check(HostLink("xp4-press", objects))
    subprocess.run([str(executable)], check=True, timeout=10)
