"""Compile the production transition engine and settings codec on the host."""
from decomp.mods.lib.settings.host_inputs import request as settings_generated
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
import pytest
from tools.sd_v2_build import SettingsCodecsRequest

pytestmark = pytest.mark.ninja_build(SettingsCodecsRequest())

MOD = Path(__file__).resolve().parents[1]
SETTINGS = MOD.parent / 'lib/settings'


class Priority(unittest.TestCase):
    def test_transitions_availability_locks_and_persistence(self):
        settings_output = settings_generated()
        output = MOD / 'out/tests/host'
        output.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=output) as directory:
            executable = Path(directory) / 'priority'
            subprocess.run([
                os.environ.get('CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                '-Wno-misleading-indentation', '-Wno-unused-function',
                '-I', str(MOD / 'tests'),
                '-I', str(MOD), '-I', str(settings_output), '-I', str(SETTINGS / 'include'), "-I", str(SETTINGS.parent / 'json/include'),
                '-I', str(SETTINGS.parent / 'cardio/include'), '-I', str(SETTINGS.parent / 'event/include'),
                        '-I', str(SETTINGS.parent / 'work/include'), '-I', str(SETTINGS.parent / 'tone-range/include'),
                str(MOD / 'priority.c'), str(MOD / 'storage.c'),
                str(SETTINGS / 'json.c'), str(SETTINGS.parent / 'json/json.c'), str(settings_output / 'actions.c'),
                str(settings_output / 'bindings.c'), str(MOD / 'tests/driver.c'),
                '-o', str(executable)], check=True, timeout=60)
            subprocess.run([str(executable)], check=True, timeout=30)


if __name__ == '__main__':
    unittest.main()
