"""Compile the production registry and SETTING CONTROL codec on the host."""
from decomp.mods.lib.settings.host_inputs import request as settings_generated
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
import pytest
from tools.sd_v2_build import SettingsCodecsRequest

pytestmark = pytest.mark.ninja_build(SettingsCodecsRequest())

COMPONENT = Path(__file__).resolve().parents[1]
SETTINGS = COMPONENT.parent / 'settings'


class Registry(unittest.TestCase):
    def test_capture_apply_compare_restore_and_the_control_section(self):
        settings_output = settings_generated()
        output = COMPONENT / 'out/tests/host'
        output.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=output) as directory:
            executable = Path(directory) / 'registry'
            subprocess.run([
                os.environ.get('CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                '-Wno-unused-function', '-Wno-unused-parameter',
                '-I', str(COMPONENT / 'tests/host'), '-I', str(COMPONENT / 'include'), '-I', str(COMPONENT / 'exr2/include'),
                '-I', str(settings_output), '-I', str(SETTINGS / 'include'), "-I", str(SETTINGS.parent / 'json/include'), '-I', str(SETTINGS.parent / 'event/include'),
                str(COMPONENT / 'custom_setting.c'), str(COMPONENT / 'exr2/custom_settings.generated.c'),
                str(SETTINGS / 'json.c'), str(SETTINGS.parent / 'json/json.c'), str(settings_output / 'actions.c'),
                str(settings_output / 'bindings.c'), str(COMPONENT / 'tests/driver.c'),
                '-o', str(executable)], check=True, timeout=60)
            subprocess.run([str(executable)], check=True, timeout=30)


if __name__ == '__main__':
    unittest.main()
