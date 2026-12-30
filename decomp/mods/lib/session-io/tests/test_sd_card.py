"""A session changes only the SD card its file was opened on."""
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[5]
LIBS = Path('decomp/mods/lib')
LIB = LIBS / 'session-io'
HERE = LIB / 'tests/sd_card'

FLAGS = ('-std=gnu11', '-Wall', '-Wextra', '-Wno-int-to-pointer-cast', '-Wno-int-to-void-pointer-cast')
INCLUDES = (HERE, LIB / 'include', *(LIBS / name / 'include' for name in (
    'cardio', 'directory', 'lifetime', 'event')), Path('decomp/app'))


@pytest.fixture(scope='module')
def check():
    objects = tuple(HostObject(source, FLAGS, INCLUDES, optional_warnings=False)
                    for source in (HERE / 'check.c', LIB / 'files.c'))
    return HostBuilder(ROOT, cc='cc').build_check(HostLink('session-io-sd-card', objects))


@pytest.mark.parametrize('scenario', ['removed', 'old-handle', 'old-handle-kept-out', 'swapped-in-flight'])
def test_sd_card(check, scenario):
    result = subprocess.run([str(check), scenario], capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stderr
