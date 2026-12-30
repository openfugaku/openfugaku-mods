"""The light pass on four cores beside the plain pass: the same bytes in checked and unchecked shots, with a block or a
thread refused, a thread lost, a lane that goes wrong, and a drawer that does all of the picture, a part of it, or loses a
lane; and no block or thread kept that can go back."""
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

HERE = Path(__file__).resolve().parent
XPP = HERE.parents[1]
LIB = XPP.parents[1]
FLAGS = ('-std=gnu11', '-fno-strict-aliasing', '-Wall', '-Wextra', '-Werror', '-Wno-unknown-pragmas', '-Wno-unused-parameter',
         '-Wno-missing-field-initializers', '-DXP4_TARGET=1', '-DXPP_STILL_LIGHT_LANES=1')
INCLUDES = (XPP / 'include', LIB / 'still-passes/include', LIB / 'frame-crew/tests',
            *(LIB / name / 'include' for name in ('look-order', 'event', 'memory', 'caches', 'timer-clock', 'halation', 'color',
                                                  'row-crew', 'frame-crew')))
SOURCES = (LIB / 'halation/halation_lanes.c', LIB / 'halation/arch/aarch64/extract_row.c', LIB / 'frame-crew/frame_crew.c',
           XPP / 'light.c', HERE / 'light_lanes_check.c')
OPTIMIZED = (('-O2',), ())
SANITIZED = (('-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined'), ('-fsanitize=address,undefined',))
EVEN = ('-DFM_HALATION_EVEN=1',)                # the X-T4's own look
BUILDS = {'plain': (OPTIMIZED, ()), 'even': (OPTIMIZED, EVEN), 'sanitized': (SANITIZED, EVEN)}


@pytest.mark.parametrize('name', BUILDS)
def test_the_pass_gives_the_plain_bytes(name):
    (extra, link), look = BUILDS[name]
    objects = tuple(HostObject(path, FLAGS + extra + look, INCLUDES, optional_warnings=False) for path in SOURCES)
    binary = HostBuilder(LIB.parents[2], cc='/usr/bin/cc').build_check(HostLink(f'light-lanes-{name}', objects, link))
    subprocess.run([str(binary)], check=True)
