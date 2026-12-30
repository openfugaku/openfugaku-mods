"""Compile the actual interpolation implementation against a host anchor provider."""
from pathlib import Path
import subprocess
import unittest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]


class Engine(unittest.TestCase):
    def test_all_half_pairs_and_color_gains(self):
        includes = (
            HostHeader('api.h', 'struct scan_options;\n'
                       'void scan_compute_export_value(const struct scan_options *, unsigned short *);\n'
                       'int ui_query_configuration_either_nonzero(int, int);\n'),
            HostHeader('x70mod.h', '#define FM_HOOK_CALL(...)\n#define X70_SHARED\n'),
        )
        flags = ('-std=c11', '-Wall', '-Wextra', f'-I{MOD.parent}/lib/film-engine/include',
                 f'-I{MOD.parent}/lib/film-engine/exr2/include', f'-I{MOD.parent}/lib/event/include')
        obj = HostObject(MOD / 'tests/engine_driver.c', flags, includes, optional_warnings=False)
        binary = HostBuilder(ROOT, cc='cc').build_check(HostLink('tone-steps-engine', (obj,)))
        subprocess.run([str(binary)], check=True)
