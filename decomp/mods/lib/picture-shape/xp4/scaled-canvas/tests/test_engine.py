"""The X-T4's border by the resize engine: the bands of every layout join and read no row that is written over; and the picture
is one pass's, also when any of the passes fails in any way."""
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

CANVAS = Path(__file__).resolve().parents[1]
LIB = CANVAS.parents[2]
MODS = LIB.parent
INSET = LIB / 'matte/inset'
TAPS = INSET / 'four-taps'
FLAGS = ('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unknown-pragmas', '-DXP4_TARGET=1', '-D__SOFTFP__')
INCLUDES = (MODS / 'include', CANVAS, INSET / 'include', TAPS / 'include', *(LIB / name / 'include' for name in (
    'capture-crop', 'row-crew', 'memory', 'caches')))
PLAN = (TAPS / 'xp4/bands.c', TAPS / 'four_taps.c', INSET / 'inset.c', INSET / 'frame.c')
SANITIZED = (('-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined'), ('-fsanitize=address,undefined',))

BANDS, ENGINE = TAPS / 'tests/bands_check.c', CANVAS / 'tests/engine_check.c'
# What engine_check.c is asked for: the end and the first of its photos, the first and the last way (1 to 7) a pass goes wrong. Or for
# the canvas around a photo.
PARTS = {'engine': '3 0', 'engine-faults-4416-a': '4 3 1 3', 'engine-faults-4416-b': '4 3 4 7', 'engine-faults-3120': '5 4',
         'engine-faults-16-9': '6 5', 'engine-own': '7 6', 'engine-faults-own-3120': '8 7', 'engine-faults-own-square': '9 8',
         'engine-around': 'around'}


@pytest.mark.parametrize('check, extra, link, photos', [
    (BANDS, *SANITIZED, ()), *((ENGINE, ('-O2',), (), part.split()) for part in PARTS.values())], ids=['bands', *PARTS])
def test_engine(check, extra, link, photos):
    sources = (*PLAN, check)
    objects = tuple(HostObject(path, FLAGS + extra, INCLUDES, optional_warnings=False) for path in sources)
    link = HostLink(f'scaled-canvas-{check.stem}', objects, link)
    binary = HostBuilder(MODS.parents[1], cc='/usr/bin/cc').build_check(link)
    subprocess.run([str(binary), *photos], check=True)
