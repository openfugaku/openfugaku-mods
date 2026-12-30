"""A mod-driven series takes its pictures one after another however long each lasts, and ends when the camera takes or
saves none or the photographer turns to something else: series_check.c runs the real series.c on a fake camera."""
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[5]
LIBS = Path('decomp/mods/lib')
TESTS = LIBS / 'capture-sequence/tests'
FLAGS = ('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-DFM_WORK_HOST_TEST', '-DX70_SHARED=',
         '-include', 'fm_event_host.h')
INCLUDES = (TESTS / 'host', *(LIBS / name / 'include' for name in (
    'capture-sequence', 'event', 'work', 'camera-state', 'timer-clock', 'critical-sections', 'memory')),
    LIBS / 'work/tests', Path('decomp/mods/include'))
SOURCES = (TESTS / 'series_check.c', TESTS / 'host/fake_camera.c', LIBS / 'capture-sequence/series.c',
           LIBS / 'event/dispatch.c', LIBS / 'work/work.c', LIBS / 'work/tests/fake.c')


def check():
    objects = tuple(HostObject(source, FLAGS, INCLUDES, optional_warnings=False) for source in SOURCES)
    return HostBuilder(ROOT, cc='cc').build_check(HostLink('capture-sequence-series', objects))


@pytest.mark.parametrize('scenario', [
    'long-exposure', 'file-before-notice', 'interval', 'self-timer', 'timer-canceled', 'press-refused',
    'press-ignored', 'file-lost', 'after-a-lost-file', 'menu-in-interval', 'playback', 'sleep',
    'sleep-in-first-picture', 'drive-changed', 'own-press', 'burst', 'no-series'])
def test_series(scenario):
    result = subprocess.run([str(check()), scenario], capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stdout
