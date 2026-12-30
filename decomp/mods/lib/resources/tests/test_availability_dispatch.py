"""The real settings dispatcher resolves colliding row registrations."""
from pathlib import Path
import subprocess
import sys
import unittest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject
from decomp.mods.lib.resources import menu_abi_inputs


ROOT = Path(__file__).resolve().parents[5]
LIB = Path(__file__).resolve().parents[1]
SETTINGS = LIB.parent / 'settings'
FLAGS = (
    '-std=c11', '-Wall', '-Wextra', '-Werror',
    '-Wno-unused-function', '-Wno-unused-parameter',
    '-Wno-pointer-to-int-cast', '-Wno-int-to-pointer-cast',
    '-ffunction-sections', '-fdata-sections',
)
INCLUDES = (
    HostHeader('api.h', '#include "fm_mod_declarations.h"\n'),
    HostHeader('actions.generated.h', ''),
    HostHeader('bindings.generated.h', ''),
    HostHeader('x70_stock_choice_limits.h', '#include "stock_choice_limits.generated.h"\n'),
    ROOT / 'decomp/mods/include',
    menu_abi_inputs.request('x30-103'),
    menu_abi_inputs.INCLUDE,
    LIB / 'include',
    SETTINGS / 'include',
    SETTINGS / 'generated',
)
LINK_FLAGS = ('-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections',)


class AvailabilityDispatchTests(unittest.TestCase):
    def test_colliding_rows_and_latest_registration_precedence(self):
        objects = tuple(
            HostObject(LIB / source, FLAGS, INCLUDES, optional_warnings=False)
            for source in ('settings.c', 'tests/availability_host_check.c')
        )
        executable = HostBuilder(ROOT, cc='cc').build_check(
            HostLink('resources-availability-host-check', objects, LINK_FLAGS)
        )
        subprocess.run([str(executable)], check=True, timeout=30)


if __name__ == '__main__':
    unittest.main()
