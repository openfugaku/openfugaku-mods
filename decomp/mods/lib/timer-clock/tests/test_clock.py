"""Count direction, reload crossings, backwards clocks and 32-bit wrap."""
import json
from pathlib import Path
import struct
import subprocess
import sys

from decomp.tools.ninja_graph import write_if_changed
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIBRARY = Path(__file__).resolve().parents[1]
ROOT = LIBRARY.parents[3]


def test_counter_clock():
    flags = ('-std=c99', '-Wall', '-Wextra', '-Werror')
    objects = tuple(HostObject(LIBRARY / name, flags, (LIBRARY / 'include',),
                               optional_warnings=False)
                    for name in ('timer_clock.c', 'tests/clock_check.c'))
    binary = HostBuilder(ROOT, cc='/usr/bin/cc').build_check(HostLink('timer-clock', objects))
    subprocess.run([str(binary)], check=True)


def test_exr2_milliseconds_never_go_back():
    check = HostObject(LIBRARY / 'tests/tick_check.c', ('-std=c99', '-Wall', '-Wextra', '-Werror'), (),
                       optional_warnings=False)
    binary = HostBuilder(ROOT, cc='/usr/bin/cc').build_check(HostLink('tick-milliseconds', (check,)))
    subprocess.run([str(binary)], check=True)
