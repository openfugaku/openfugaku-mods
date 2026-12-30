"""One press takes the frames READY shows, however long each lasts, and nothing after the series: series_check.c runs
the real FOCUS BKT, its shooting display and lib/capture-sequence's series on a fake camera."""
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[4]
MODS = Path('decomp/mods')
LIBS = MODS / 'lib'
TESTS = MODS / 'focus-bkt/tests'
FLAGS = ('-std=gnu11', '-Wall', '-Wextra', '-Wno-unused-function', '-Wno-unused-const-variable',
         '-DFM_WORK_HOST_TEST', '-include', 'fm_event_host.h')
INCLUDES = (TESTS / 'series_host', LIBS / 'capture-sequence/tests/host', MODS / 'focus-bkt', MODS / 'include',
            LIBS / 'work/tests',
            *(LIBS / name / 'include' for name in (
                'work', 'event', 'critical-sections', 'timer-clock', 'camera-state', 'capture-sequence',
                'picture-effects', 'focus', 'power-hold', 'actions', 'menu-tree', 'input', 'settings', 'json',
                'lifetime', 'cardio', 'memory', 'menu', 'menu-text', 'stock-menu', 'still-drive-mode',
                'drive-modes', 'menu-kind')),
            Path('decomp/app'))
SOURCES = (TESTS / 'series_check.c', MODS / 'focus-bkt/move.c', MODS / 'focus-bkt/prompt.c',
           LIBS / 'capture-sequence/series.c', LIBS / 'capture-sequence/tests/host/fake_camera.c',
           LIBS / 'json/json.c', LIBS / 'event/dispatch.c', LIBS / 'work/work.c', LIBS / 'work/tests/fake.c')


def check():
    objects = tuple(HostObject(source, FLAGS, INCLUDES, optional_warnings=False) for source in SOURCES)
    return HostBuilder(ROOT, cc='cc').build_check(HostLink('focus-bkt-series', objects))


@pytest.mark.parametrize('scenario', [
    'whole-series', 'long-exposure', 'file-before-notice', 'self-timer', 'focus-switched-before-file',
    'drive-changed-before-file', 'menu-in-interval', 'press-refused', 'file-lost', 'lens-stuck',
    'sleep-in-interval', 'sleep-after-two-frames', 'playback-after-two-frames', 'playback-in-interval',
    'focus-bkt-turned-off-after-two-frames', 'stock-drive-after-two-frames', 'autofocus-after-two-frames',
    'sleep-in-first-exposure', 'sleep-before-first-file', 'sleep-while-pressed', 'ring-turned-at-ready',
    'near-points', 'inexact-lens', 'ends-at-infinity', 'no-reading-at-first-exposure', 'no-reading-between-frames',
    'no-reading-after-move', 'reading-never-comes', 'reading-lost-for-good', 'no-reading-in-guide'])
def test_series(scenario):
    result = subprocess.run([str(check()), scenario], capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stdout
