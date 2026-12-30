"""Host checks for the developer mailbox logic: layout, guard latch, Auto Power Off hold, setting allowlist."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIBRARY = Path(__file__).resolve().parents[1]
ROOT = LIBRARY.parents[3]


def test_dev_services_logic():
    flags = ('-std=c11', '-Wall', '-Wextra', '-Werror')
    objects = tuple(HostObject(LIBRARY / name, flags, (LIBRARY / 'include',), optional_warnings=False)
                    for name in ('dev_services_logic.c', 'tests/dev_services_logic_check.c'))
    binary = HostBuilder(ROOT, cc='/usr/bin/cc').build_check(HostLink('dev-services-logic', objects))
    subprocess.run([str(binary)], check=True)
