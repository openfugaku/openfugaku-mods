"""Station Wi-Fi control against a recording fake stock backend."""
from decomp.mods.lib.settings.host_inputs import request as settings_generated

import os
from pathlib import Path
import subprocess
import unittest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from tools.ctest.ninja import HostBuilder, HostLink, HostObject
import pytest
from tools.sd_v2_build import SettingsCodecsRequest

pytestmark = pytest.mark.ninja_build(SettingsCodecsRequest())

SETTINGS = LIB.parent / "settings"
DOCUMENTS = LIB.parent / "sd-boot-v2-documents"


def build_check() -> Path:
    settings_output = settings_generated()
    flags = ("-std=c99", "-Wall", "-Wextra", "-Werror", "-DX70_WIFI_TEST")
    includes = (LIB / "include", LIB / "private", LIB / "tests",
                settings_output, SETTINGS / "include", SETTINGS.parent / "json/include", DOCUMENTS / "include",
                DOCUMENTS / "generated", LIB.parent / "cardio/include")
    sources = (
        *(LIB / name for name in ("wifi_control.c", "wifi_networks.c", "cardio_networks.c",
                                  "tests/fake_stock.c", "tests/fake_cardio.c", "tests/check.c")),
        SETTINGS / "json.c", SETTINGS.parent / "json/json.c",
        settings_output / 'actions.c',
        settings_output / 'bindings.c',
        *sorted((DOCUMENTS / "generated").glob("*.generated.c")),
    )
    objects = tuple(HostObject(source, flags, includes, optional_warnings=False)
                    for source in sources)
    builder = HostBuilder(ROOT, cc=os.environ.get("CC", "cc"))
    return builder.build_check(HostLink("wifi-control-host", objects))


class HostCheck(unittest.TestCase):
    def test_state_machine_and_saved_networks(self):
        subprocess.run([build_check()], check=True, timeout=10)


if __name__ == "__main__":
    unittest.main()
