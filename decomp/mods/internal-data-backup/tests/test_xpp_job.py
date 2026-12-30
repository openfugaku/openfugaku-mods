"""Run the XPP backup job with deferred SD card completions and mocked native I/O."""
from pathlib import Path
import subprocess
import sys

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

COMPONENT = Path(__file__).resolve().parents[1]
ROOT = COMPONENT.parents[2]


SANITIZER = '-fsanitize=address,undefined'
# lib/memory/xp4 deals in physical addresses below 1 GiB: a fixed link, with an empty mod image.
LEASE_LINK = ('-no-pie', '-Wl,--section-start=.spare=0x10000000',
              *(f'-Wl,--defsym=__x70mod_{region}_{end}=0' for region in ('region', 'text_region', 'bulk_region')
                for end in ('start', 'end')))


def _heap(library, flags, includes):
    host = COMPONENT / 'tests/host'
    return [HostObject(path, flags, includes, optional_warnings=False) for path in (
        host / 'heap.c', COMPONENT / 'xpp/block_heap.c')], ()


def _lease(library, flags, includes):
    """The real X-Processor 4 spare-memory allocator with fake ranges, cache and core-1 hooks."""
    host = COMPONENT / 'tests/host'
    names = ('caches', 'core1-caches', 'memory', 'spare-memory')
    includes = (*includes, *(library / name / 'include' for name in names))
    allocator = (host / 'lease', COMPONENT.parent / 'include', *includes[1:])
    return [HostObject(host / 'lease.c', flags, includes, optional_warnings=False),
            HostObject(COMPONENT / 'xpp/block_lease.c', flags, includes, optional_warnings=False),
            HostObject(library / 'memory/xp4/spare_memory.c', ('-std=gnu11', *flags[1:]), allocator,
                       optional_warnings=False)], LEASE_LINK


@pytest.fixture(scope='module', params=[('TEST', _heap, 0), ('XT2', _heap, 0), ('XS10', _lease, 0x10000)],
                ids=['TEST-heap', 'XT2-heap', 'XS10-lease'])
def backup_job(request):
    """Four- and three-letter body prefixes (XT20_001.IMG and XT2_001.IMG are both 8.3 names), both block sources, and a
    window whose last 64 KiB the stock reader refuses."""
    return _build_job(*request.param)


def _build_job(prefix, block, unread_tail, extra_flags=()):
    if block is _lease and sys.platform != 'linux':
        pytest.skip('the lease check links its spare memory at a fixed low address')
    library = COMPONENT.parent / 'lib'
    host = COMPONENT / 'tests/host'
    flags = ('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-DA7_CARD_TARGET', SANITIZER, *extra_flags,
             f'-DFM_INTERNAL_BACKUP_PREFIX="{prefix}"', *(('-fno-pie',) if block is _lease else ()),
             *((f'-DFM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES={unread_tail:#x}',) if unread_tail else ()))
    includes = (host, *(library / name / 'include' for name in (
        'cardio', 'checksum', 'lifetime', 'power-hold', *(('caches',) if unread_tail else ()))),
        COMPONENT.parent / 'include')
    storage, link = block(library, flags, includes)
    objects = (*(HostObject(path, flags, includes, optional_warnings=False) for path in (
        host / 'job.c', library / 'checksum/crc32.c')), *storage)
    return HostBuilder(ROOT, cc='cc').build_check(
        HostLink(f'internal-data-backup-xpp-job-{prefix.lower()}', objects, flags=(SANITIZER, *link)))


@pytest.mark.parametrize('scenario', [
    'full-backup', 'fallback', 'wrap-detected', 'allocation-failure', 'second-backup', 'cancel', 'cancel-parked',
    'play-during-write', 'quiesce-close', 'quiesce-close-transition', 'timeout', 'close-timeout',
    'refused-timeout', 'sd-failure', 'sd-failure-fallback', 'close-failure',
    'read-failure', 'read-failure-parked', 'sd-card-changed',
])
def test_xpp_backup_job(backup_job, scenario):
    subprocess.run([str(backup_job), scenario], check=True, timeout=10)


@pytest.fixture(scope='module')
def exact_path_job():
    return _build_job('X10F', _heap, 0, ('-DXPP_CARDIO_NO_LIST',))


@pytest.mark.parametrize('scenario', [
    'fallback', 'full-backup', 'probe-error', 'probe-lost', 'probe-handle', 'probe-full', 'probe-cancel',
    'probe-timeout',
])
def test_backup_without_directory_listing(exact_path_job, scenario):
    subprocess.run([str(exact_path_job), scenario], check=True, timeout=10)
