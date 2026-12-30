"""One rule per medium: a sleep with the same SD card changes nothing, and
another SD card, or one that a computer changed, is read again and can be
written at once (exr2/medium)."""
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[5]
MODS = Path('decomp/mods')
LIBS = MODS / 'lib'
CARDIO = LIBS / 'cardio'
HERE = CARDIO / 'tests/sd_card'

FLAGS = ('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-Wno-pointer-to-int-cast',
         '-DFM_WORK_HOST_TEST')
INCLUDES = (HERE, CARDIO / 'tests/host', CARDIO / 'include', CARDIO / 'exr2/include',
            *(LIBS / name / 'include' for name in (
                'work', 'critical-sections', 'memory', 'timer-clock', 'camera-state', 'directory',
                'cardio-job-engine', 'event')),
            LIBS / 'work/tests', Path('decomp/app'))


@pytest.fixture(scope='module')
def check():
    sources = (HERE / 'check.c', HERE / 'stock.c', HERE / 'medium.c',
               *(CARDIO / f'fm_cardio_{part}.c' for part in ('media', 'queue', 'files', 'pacers')),
               CARDIO / 'camera/requests.c', CARDIO / 'exr2/listing.c',
               CARDIO / 'exr2/medium/selected-device/device.c',
               CARDIO / 'exr2/stock-busy/stock_busy.c',
               CARDIO / 'exr2/reported-writes/reported_writes.c', CARDIO / 'exr2/unheld-close/unheld_close.c',
               LIBS / 'directory/directory.c',
               LIBS / 'work/work.c', LIBS / 'work/tests/fake.c')
    objects = tuple(HostObject(source, FLAGS, INCLUDES) for source in sources)
    return HostBuilder(ROOT, cc='cc').build_check(HostLink('cardio-sd-card-medium', objects))


def run(check, *arguments):
    result = subprocess.run([str(check), *map(str, arguments)], capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stderr
    return result.stdout


@pytest.mark.parametrize('scenario', [
    'same', 'swapped-asleep', 'swapped-awake', 'removed-asleep', 'changed', 'film-added',
    'cut-then-changed', 'unreadable-identity', 'photo-after-the-wake', 'photo-during-the-listing',
    'asleep-again', 'read-cut-off', 'no-write-time',
    'swapped-after-a-bounce', 'save-waits-same', 'save-waits-swapped', 'reopened',
    'swapped-before-the-close', 'swapped-before-a-reopen', 'swapped-during-the-opening',
    'swapped-after-the-check',
    'bounce-while-deciding', 'taken-out-not-closed',
    'asleep-before-the-first-list', 'asleep-before-the-first-read', 'film-added-before-the-first-list',
    'changed-before-the-first-list', 'swapped-before-the-first-list', 'asleep-twice-before-the-first-list',
    'film-save-then-sleep', 'open-files',
])
def test_medium(check, scenario):
    run(check, scenario)


@pytest.mark.parametrize('missing', [0, 1])
@pytest.mark.parametrize('size', [700, 1280, 2000])
def test_a_save_cut_off_before_any_of_its_requests_loses_nothing(check, size, missing):
    completed = [run(check, 'cut', size, request, -1, missing) == 'complete\n' for request in range(12)]
    assert not completed[0] and completed[-1]
    assert completed == sorted(completed)


@pytest.mark.parametrize('missing', [0, 1])
@pytest.mark.parametrize('size', [700, 1280, 2000])
@pytest.mark.parametrize('written', [0, 512, 1024, 1536])
def test_a_save_cut_off_inside_its_write_loses_nothing(check, size, written, missing):
    run(check, 'cut', size, -1, written, missing)


def test_reading_in_parts_decides_as_reading_whole_sectors():
    source = HostObject(HERE / 'content.c', (*FLAGS, '-O2'), INCLUDES)
    run(HostBuilder(ROOT, cc='cc').build_check(HostLink('cardio-sd-card-content', (source,))))
