"""Host check of lib/films/xt4's per-profile latch (latch.c): a live build's slot computation between a still
build's slot computation and its later stages leaves the still's answer alone."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[7]
LIB = Path(__file__).resolve().parents[1]
FLAGS = ('-std=c11', '-Wall', '-Wextra', '-Werror', '-pthread')


def test_each_profile_reads_its_own_answer():
    include = ((LIB / 'include').relative_to(ROOT),)
    objects = tuple(HostObject(path.relative_to(ROOT), FLAGS, include, optional_warnings=False)
                    for path in (LIB / 'tests/latch_check.c', LIB / 'latch.c'))
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink('films-xt4-latch', objects, libraries=('-pthread',)))
    subprocess.run([str(executable)], check=True)


def test_no_interleaving_mixes_two_keys():
    """Other builds take over every entry between any two accesses of a get, a set or a take (latch_interleave_check.c
    includes latch.c)."""
    check = HostObject((LIB / 'tests/latch_interleave_check.c').relative_to(ROOT), FLAGS,
                       ((LIB / 'include').relative_to(ROOT),), optional_warnings=False)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink('films-xt4-latch-interleave', (check,)))
    subprocess.run([str(executable)], check=True)
