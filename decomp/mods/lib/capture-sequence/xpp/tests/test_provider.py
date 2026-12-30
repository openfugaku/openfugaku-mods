"""The X-Processor Pro part tells a picture once and waits for its record before it calls the camera at rest:
provider_check.c runs it on a stock camera of variables."""
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[6]
LIBS = Path('decomp/mods/lib')
TESTS = LIBS / 'capture-sequence/xpp/tests'
INCLUDES = (TESTS / 'host', LIBS / 'capture-sequence/tests/host',
            *(LIBS / name / 'include' for name in ('camera-state', 'event', 'focus', 'still-passes')))


def check():
    source = HostObject(TESTS / 'provider_check.c',
                        ('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-include', 'fm_event_host.h'), INCLUDES,
                        optional_warnings=False)
    return HostBuilder(ROOT, cc='cc').build_check(HostLink('capture-sequence-xpp', (source,)))


@pytest.mark.parametrize('scenario', ['pictures', 'rest', 'shutter', 'display'])
def test_provider(scenario):
    result = subprocess.run([str(check()), scenario], capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stdout + result.stderr
