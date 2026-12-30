"""HALATION's lanes (X-Processor 4) give the plain passes' light and picture, byte for byte, whatever shares the rows out."""
from pathlib import Path
import subprocess

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIBRARY = Path(__file__).resolve().parents[1]
CREW = LIBRARY.parent / 'frame-crew'
ROOT = LIBRARY.parents[3]
FLAGS = ('-std=gnu11', '-fno-strict-aliasing', '-Wall', '-Wextra', '-Werror', '-Wno-unknown-pragmas')
BUILDS = {
    'plain': (('-O2',), (), 400),
    'even': (('-O2', '-DFM_HALATION_EVEN=1'), (), 400),
    'sanitized': (('-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined'),
                  ('-fsanitize=address,undefined',), 80),
}


@pytest.mark.parametrize('name', BUILDS)
def test_lanes_give_the_plain_bytes(name):
    extra, link, rounds = BUILDS[name]
    includes = (LIBRARY / 'include', LIBRARY.parent / 'color/include', LIBRARY.parent / 'row-crew/include',
                CREW / 'include', CREW / 'tests')
    sources = (LIBRARY / 'halation_lanes.c', LIBRARY / 'arch/aarch64/extract_row.c', CREW / 'frame_crew.c',
               LIBRARY / 'tests/lanes_check.c')
    objects = tuple(HostObject(path, FLAGS + extra, includes, optional_warnings=False) for path in sources)
    binary = HostBuilder(ROOT, cc='/usr/bin/cc').build_check(HostLink(f'halation-lanes-{name}', objects, link))
    subprocess.run([str(binary), '7', str(rounds)], check=True)
