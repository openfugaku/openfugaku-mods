"""The light pass at size L with a DSP that the check plays: the plain pass's bytes through its way, busy, late, wrong, or with a
lane lost. The cases are split into parts that can run side by side."""
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

HERE = Path(__file__).resolve().parent
XP4 = HERE.parent / 'xp4'
LIB = HERE.parents[1]
LANES = LIB / 'still-passes/xpp/light-lanes'
FLAGS = ('-std=gnu11', '-fno-strict-aliasing', '-Wall', '-Wextra', '-Werror', '-Wno-unknown-pragmas', '-Wno-unused-parameter',
         '-Wno-missing-field-initializers', '-DXP4_TARGET=1', '-DXPP_STILL_LIGHT_LANES=1', '-DFM_HALATION_EVEN=1')     # the X-T4's own look
INCLUDES = (HERE.parent / 'include', LIB / 'still-passes/xpp/include', LIB / 'still-passes/include',
            LIB.parent / 'include', LIB / 'frame-crew/tests',
            *(LIB / name / 'include' for name in ('look-order', 'event', 'memory', 'caches', 'timer-clock', 'halation', 'color',
                                                  'row-crew', 'frame-crew', 'fast-clarity')))
SOURCES = (LIB / 'halation/halation_lanes.c', LIB / 'halation/arch/aarch64/extract_row.c', LIB / 'frame-crew/frame_crew.c',
           LIB / 'still-passes/xpp/light.c', XP4 / 'dsp/hd_draw.c', XP4 / 'dsp/hd_image.generated.c', HERE / 'dsp_pass_check.c')
BUILDS = {'plain': (('-O2',), ()),
          'sanitized': (('-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined'), ('-fsanitize=address,undefined',))}
PARTS = {'shots': 1, 'late': 1, 'messages': 4, 'lost': 4, 'lost-late': 4}


@pytest.mark.parametrize('part', [f'{name}-{k + 1}-of-{parts}' for name, parts in PARTS.items() for k in range(parts)])
@pytest.mark.parametrize('build', BUILDS)
def test_the_pass_gives_the_plain_bytes(build, part):
    extra, link = BUILDS[build]
    objects = tuple(HostObject(path, FLAGS + extra, INCLUDES, optional_warnings=False) for path in SOURCES)
    binary = HostBuilder(LIB.parents[2], cc='/usr/bin/cc').build_check(HostLink(f'fast-halation-{build}', objects, link))
    name, k, _, parts = part.rsplit('-', 3)
    subprocess.run([str(binary), name, str(int(k) - 1), parts], check=True)
