"""Caller-driven deferred completion, failure, timeout and cancellation."""
from pathlib import Path
import subprocess
import sys
import pytest
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
CHECKSUM = LIB.parent / 'checksum'
CHECKSUM_OBJECT = HostObject(CHECKSUM / 'crc32.c', includes=(CHECKSUM / 'include',))

@pytest.fixture(scope='module')
def executable():
    includes = (LIB / 'tests/host', LIB / 'include', LIB.parents[1] / 'include',
                LIB.parent / 'cardio/include',
                CHECKSUM / 'include', LIB.parent / 'caches/include')
    flags = ('-std=c11', '-Wall', '-Wextra', '-Werror')
    if sys.platform == 'darwin':
        # The firmware's ELF section placement is immaterial to this host test.
        flags += ('-Dsection(x)=unused',)
    obj = HostObject(LIB / 'tests/host/poll.c', flags, includes, optional_warnings=False)
    return HostBuilder(ROOT, cc='cc').build_check(HostLink('nand-backup-poll', (obj, CHECKSUM_OBJECT)))

@pytest.mark.parametrize('scenario', [*range(16), 23, 24, 25])
def test_deferred_job_progress(executable, scenario):
    subprocess.run([str(executable), str(scenario)], check=True, timeout=5)


@pytest.fixture(scope='module')
def lease():
    includes = (LIB / 'tests/host', LIB / 'include', LIB.parents[1] / 'include',
                LIB.parent / 'cardio/include',
                CHECKSUM / 'include', LIB.parent / 'caches/include', LIB.parent / 'spare-memory/include',
                LIB.parent / 'memory/include')
    flags = ('-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-pointer-to-int-cast')
    if sys.platform == 'darwin':
        # The firmware's ELF section placement is immaterial to this host test.
        flags += ('-Dsection(x)=unused',)
    obj = HostObject(LIB / 'tests/host/lease.c', flags, includes, optional_warnings=False)
    return HostBuilder(ROOT, cc='cc').build_check(HostLink('nand-backup-lease', (obj, CHECKSUM_OBJECT)))


@pytest.mark.parametrize('scenario', range(8))
def test_the_lease_outlives_a_late_write_and_waits_for_a_step(lease, scenario):
    subprocess.run([str(lease), str(scenario)], check=True, timeout=5)


def test_one_job_holds_the_block_buffer():
    includes = (LIB / 'tests/host', LIB / 'include', LIB.parents[1] / 'include',
                LIB.parent / 'spare-memory/include',
                LIB.parent / 'memory/include')
    # blocks.c passes the buffer to the stock request as a 32-bit word; the host is 64-bit.
    flags = ('-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-pointer-to-int-cast')
    if sys.platform == 'darwin':
        # The firmware's ELF section placement is immaterial to this host test.
        flags += ('-Dsection(x)=unused',)
    obj = HostObject(LIB / 'tests/host/blocks.c', flags, includes, optional_warnings=False)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink('nand-backup-blocks', (obj,)))
    subprocess.run([str(executable)], check=True, timeout=5)


@pytest.mark.parametrize('scenario', (20, 21, 22))
def test_crc_paths(executable, scenario):
    subprocess.run([str(executable), str(scenario)], check=True, timeout=5)
