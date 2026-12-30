"""The stage-1 installer on a host NAND: driver ownership, one block per write, retries."""
from pathlib import Path
import subprocess
import sys
import zlib

import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

MOD = Path(__file__).resolve().parents[1]
MODS = MOD.parent
ROOT = MODS.parents[1]
LIB = MODS / 'lib'
BLOCK_BYTES = 0x20000
STAGE1 = 3


def block(index, patched=False):
    """tests/host/install_check.c's fill(), and its two runs."""
    data = bytearray((offset if index == STAGE1 else offset * 13 + index) & 0xff
                     for offset in range(BLOCK_BYTES))
    if patched:
        data[0x40:0x44] = bytes(range(0xa0, 0xa4))
        data[0x1000:0x1008] = bytes(range(0xb0, 0xb8))
    return bytes(data)


@pytest.fixture(scope='module')
def executable():
    includes = (MOD / 'tests/host', MOD, LIB / 'nand-backup/include', LIB / 'checksum/include',
                LIB / 'spare-memory/include', LIB / 'memory/include')
    # blocks.c passes the buffer to the stock request as a 32-bit word; the host is 64-bit.
    flags = ('-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-pointer-to-int-cast',
             f'-DSTOCK_CRC32={zlib.crc32(block(STAGE1)):#010x}u',
             f'-DPATCHED_CRC32={zlib.crc32(block(STAGE1, patched=True)):#010x}u',
             f'-DSECOND_CRC32={zlib.crc32(block(STAGE1 + 1)):#010x}u')
    if sys.platform == 'darwin':
        # The firmware's ELF section placement is immaterial to this host test.
        flags += ('-Dsection(x)=unused',)
    check = HostObject(MOD / 'tests/host/install_check.c', flags, includes, optional_warnings=False)
    crc32 = HostObject(LIB / 'checksum/crc32.c', includes=(LIB / 'checksum/include',))
    return HostBuilder(ROOT, cc='cc').build_check(HostLink('stage1-install-host', (check, crc32)))


@pytest.mark.parametrize('scenario', (*range(10), *range(11, 20)))
def test_installer_owns_the_driver_and_writes_one_block(executable, scenario):
    subprocess.run([str(executable), str(scenario)], check=True, timeout=20)
