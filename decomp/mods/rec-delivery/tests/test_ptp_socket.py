"""Exercise production socket setup and pacing with the recording BSD backend."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject


def test_ptp_socket():
    mod = Path(__file__).resolve().parents[1]
    lib = mod.parent / 'lib'
    bsd = lib / 'bsd-sockets'
    includes = (mod, lib / 'tasks/include', lib / 'hardware-trace/include', lib / 'timer-clock/include', bsd / 'include', bsd / 'private', bsd / 'tests')
    sources = (mod / 'socket.c', mod / 'flight.c',
               mod / 'tests/flight_fixture.c', mod / 'ptp.c', mod / 'tests/ptp_socket.c',
               bsd / 'bsd_socket.c', bsd / 'tests/fake_stock.c')
    flags = ('-std=gnu99', '-Wall', '-Wextra', '-Werror', '-DX70_BSD_TEST')
    objects = tuple(HostObject(path, flags, includes, optional_warnings=False) for path in sources)
    binary = HostBuilder(mod.parents[2], cc='cc').build_check(HostLink('rec-ptp-socket', objects))
    subprocess.run([binary], check=True, timeout=10)
