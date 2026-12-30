"""The X-T3 APERTURE live action steps once per click when stock reports the f-number late.

Compiles xpp/xt3-511/aperture.c with a simulated lens that applies a step at once but reports the f-number only
later, through the tools.ctest Ninja graph, and drives dial clicks against it.
"""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
HOST = Path(__file__).resolve().parent / "host-xt3-aperture"

INCLUDES = (
    HOST,
    LIB / "xpp",
    LIB.parent / "stock-settings/xp4/include",
    LIB.parent / "stock-settings/include",
    )

FLAGS = ("-std=c11", "-Wall", "-Wextra", "-Werror")


def test_one_click_is_one_step_while_the_lens_reports_late():
    objects = (
        HostObject(LIB / "xpp/xt3-511/aperture.c", FLAGS, INCLUDES, optional_warnings=False),
        HostObject(HOST / "aperture_driver.c", FLAGS, INCLUDES, optional_warnings=False),
        )
    executable = HostBuilder(ROOT).build_check(HostLink("xt3-aperture", objects))
    subprocess.run([str(executable)], check=True, timeout=10)
