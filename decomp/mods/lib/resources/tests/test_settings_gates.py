"""Settings gates and the translate-form current value on the host, with the
real dispatcher and fake stock entry trampolines."""
from pathlib import Path
import subprocess
import sys
import unittest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject
from decomp.mods.lib.resources import menu_abi_inputs


ROOT = Path(__file__).resolve().parents[5]
RESOURCES = Path(__file__).resolve().parents[1]
GATES = RESOURCES / 'settings'
SETTINGS = RESOURCES.parent / 'settings'
FLAGS = (
    '-std=gnu11', '-Wall', '-Wextra', '-Werror',
    '-Wno-unused-function', '-Wno-unused-parameter',
    '-Wno-pointer-to-int-cast', '-Wno-int-to-pointer-cast',
    '-ffunction-sections', '-fdata-sections',
)


def target_header():
    """Switch cases 5..68: id 6 takes the default case and displays purely,
    id 7 is an impure case of its own, id 8 a pure one; outside is pure."""
    constants = dict(FORM=1, DISPLAY_PHASE=1, SELECT_PHASE=0xe, CASE_FIRST=5, CASE_COUNT=64, DEFAULT_PURE=1)
    for n in range(32):
        constants[f'DEFAULT_CASES_{n}'] = 0b10 if n == 0 else 0
        constants[f'DISPLAY_PURE_{n}'] = 0b1010 if n == 0 else 0
    return ''.join(f'#define X70MOD_SETTINGS_TRANSLATE_{name} {value:#x}u\n'
                   for name, value in constants.items())


INCLUDES = (
    HostHeader('api.h', '#include "fm_mod_declarations.h"\n'),
    HostHeader('actions.generated.h', ''),
    HostHeader('bindings.generated.h', ''),
    HostHeader('x70_stock_choice_limits.h', '#include "stock_choice_limits.generated.h"\n'),
    HostHeader('x70mod_target.h', target_header()),
    ROOT / 'decomp/mods/include',
    menu_abi_inputs.request('x30-103'),
    menu_abi_inputs.INCLUDE,
    RESOURCES / 'include',
    SETTINGS / 'include',
    SETTINGS / 'generated',
)
LINK_FLAGS = ('-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections',)


class SettingsGatesTests(unittest.TestCase):
    def test_routes_translate_current_and_stock_reads(self):
        objects = tuple(
            HostObject(path, FLAGS, INCLUDES, optional_warnings=False)
            for path in (RESOURCES / 'settings.c', GATES / 'gates.c', GATES / 'current_form.c',
                         RESOURCES / 'tests/settings_gates_host_check.c'))
        executable = HostBuilder(ROOT, cc='cc').build_check(
            HostLink('settings-gates-host-check', objects, LINK_FLAGS))
        subprocess.run([str(executable)], check=True, timeout=30)


if __name__ == '__main__':
    unittest.main()
