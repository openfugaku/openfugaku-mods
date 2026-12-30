"""The recipe files load at power on without timed waits between SD card jobs.

card.c takes two steps per file. A body whose wiring gives `cardio/pace` no source takes each
one 300 ms after the last, so 110 recipes took about 68 s. The boot pump
(pace.c) takes the next step when the SD card job completes. It needs
the body to report every camera-state change (`camera_mode_store_coverage`),
so each body that does must link it.
"""
import json
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[4]
MODS = Path('decomp/mods')
LIBS = MODS / 'lib'
TESTS = MODS / 'recipes/tests'
def wiring(body):
    target = json.loads((ROOT / MODS / 'targets' / f'{body}.json').read_text())
    profile = target.get('library_wiring', body)
    return json.loads((ROOT / MODS / 'targets/wiring' / f'{profile}.json').read_text())


BODIES = sorted(
    path.stem for path in (ROOT / MODS / 'targets').glob('*.json')
    if json.loads(path.read_text()).get('camera_mode_store_coverage'))

FLAGS = ('-std=gnu11', '-Wall', '-Wextra', '-Wno-misleading-indentation', '-Wno-unused-function',
         '-DFM_WORK_HOST_TEST', '-DFM_FEATURE_KEY=270')
INCLUDES = (TESTS / 'boot_load_host', MODS / 'recipes', MODS / 'include', LIBS / 'work/tests',
            LIBS / 'custom-settings/exr2/include', LIBS / 'films/include',
            *(LIBS / name / 'include' for name in (
                'work', 'event', 'critical-sections', 'memory', 'timer-clock', 'poll', 'camera-state', 'cardio',
                'lifetime', 'settings', 'json', 'features', 'input', 'custom-settings', 'recipe-files')),
            Path('decomp/app'))  # lifetime's platform/boot/loadtest.h


def check(body):
    paced = wiring(body)['sources']['cardio/pace'] == ['pace.c']
    flags = (*FLAGS, '-DBODY_PACED') if paced else FLAGS
    sources = (TESTS / 'boot_load_check.c', TESTS / 'boot_load_pace.c', LIBS / 'work/work.c',
               LIBS / 'work/tests/fake.c', LIBS / 'poll/poll.c',
               LIBS / 'recipe-files/names.c', LIBS / 'recipe-files/listing.c')
    objects = tuple(HostObject(source, flags, INCLUDES, optional_warnings=False) for source in sources)
    return HostBuilder(ROOT, cc='cc').build_check(
        HostLink('recipes-boot-load-' + ('paced' if paced else 'unpaced'), objects))


def test_the_exr2_bodies_are_checked():
    assert {'x70-110', 'xe2-411', 'xe2s-111', 'xt10-131'} <= set(BODIES)


@pytest.mark.parametrize('body', BODIES)
@pytest.mark.parametrize('scenario', ['no-timed-waits', 'shot', 'removed', 'asleep', 'read-again', 'write-cut-off', 'hidden'])
def test_power_on_load(body, scenario):
    result = subprocess.run([str(check(body)), scenario], capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, f'{body} paces with {wiring(body)['sources']['cardio/pace']}: {result.stdout}'


@pytest.mark.parametrize('body', BODIES)
def test_the_pump_has_its_gates(body):
    """Photos, playback and stock's own SD card use come first: the pump asks
    this body's stock-busy gate before each step."""
    selected = wiring(body)
    assert selected['sources']['cardio/pace'] == ['pace.c']
    assert {'cardio/exr2/pace-gates', 'cardio/exr2/stock-busy'} <= set(selected['libs']['cardio'])
