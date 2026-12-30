"""Contract check of the developer mailbox service over a fake camera (host build)."""
from pathlib import Path
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject

LIBRARY = Path(__file__).resolve().parents[1]
LOGIC = LIBRARY.parent / 'dev-services-logic'
ROOT = LIBRARY.parents[3]


def test_service_contract():
    flags = ('-std=c11', '-Wall', '-Wextra', '-Werror')
    includes = (LIBRARY / 'include', LOGIC / 'include')
    objects = tuple(HostObject(path, flags, includes, optional_warnings=False)
                    for path in (LIBRARY / 'dev_services.c', LOGIC / 'dev_services_logic.c',
                                 LIBRARY / 'tests/dev_services_check.c'))
    binary = HostBuilder(ROOT, cc='/usr/bin/cc').build_check(HostLink('dev-services', objects))
    subprocess.run([str(binary)], check=True)
