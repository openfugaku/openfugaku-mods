#!/usr/bin/env python3
"""Run the OTA update flow against an in-memory card and HTTP stand-in."""
from decomp.mods.lib.settings.host_inputs import request as settings_generated
import os
from pathlib import Path
import subprocess
import unittest
import pytest
from tools.sd_v2_build import SettingsCodecsRequest

pytestmark = pytest.mark.ninja_build(SettingsCodecsRequest())

MOD = Path(__file__).resolve().parents[1]
LIBS = MOD.parent / "lib"
DOCUMENTS = LIBS / "sd-boot-v2-documents"
SETTINGS = LIBS / "settings"
BUILD = MOD / "out/tests/host"


def sources():
    settings_output = settings_generated()
    return [
        MOD / "ota_update.c",
        MOD / "camera_card.c",
        MOD / "tests/host.c",
        LIBS / "ota-client/ota_client.c",
        LIBS / "sd-boot-v2-store/ota_store.c",
        LIBS / "tls-roots/tls_roots.c",
        LIBS / "boot-message/boot_message.c",
        LIBS / "wifi-control/wifi_networks.c",
        SETTINGS / "json.c", SETTINGS.parent / "json/json.c",
        settings_output / 'actions.c',
        settings_output / 'bindings.c',
        *sorted((DOCUMENTS / "generated").glob("*.generated.c")),
    ]


def include_paths():
    settings_output = settings_generated()
    return [
        MOD / "tests/include",
        MOD,
        LIBS / "ota-client/include",
        LIBS / "sd-boot-v2-store/include",
        LIBS / "tls-roots/include",
        LIBS / "boot-message/include",
        DOCUMENTS / "include",
        DOCUMENTS / "generated",
        settings_output, SETTINGS / "include", SETTINGS.parent / "json/include",
        LIBS / "corehttp/include",
        LIBS / "net-platform/include",
        LIBS / "net-worker/include",
        LIBS / "stack-budget/include",
        LIBS / "nuttx-net/include",
        LIBS / "wifi-control/include",
        LIBS / "cardio/include",
        LIBS / "caches/include",
        LIBS / "fujimod-setup/include",
        LIBS / "fujimod-setup/updates/include",
    ]


class HostUpdate(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        BUILD.mkdir(parents=True, exist_ok=True)
        executable = BUILD / "update"
        command = [os.environ.get("CC", "cc"), "-std=gnu99", "-O1", "-g",
                   "-Wall", "-Wextra", "-DXPP_CARDIO_STOCK_GATE=1", "-Wno-unused-parameter",
                   "-Wno-unused-function"]
        for path in include_paths():
            command.extend(["-I", str(path)])
        command.extend(str(path) for path in sources())
        command.extend(["-o", str(executable)])
        result = subprocess.run(command, capture_output=True, text=True)
        if result.returncode != 0:
            raise AssertionError(result.stdout + result.stderr)
        cls.executable = executable

    def test_update_scenarios(self):
        result = subprocess.run([str(self.executable)], cwd=BUILD,
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(result.stdout.strip(), "ok")


if __name__ == "__main__":
    unittest.main()
