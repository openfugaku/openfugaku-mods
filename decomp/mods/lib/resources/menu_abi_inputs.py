"""Host compiles of x70_menu_abi.h: the EXR II menu ABI that stock-menu/exr2/abi
generates for one firmware, as a host generator request and include roots."""
from pathlib import Path
import runpy

ROOT = Path(__file__).resolve().parents[4]
ABI = ROOT / 'decomp/mods/lib/stock-menu/exr2/abi'
# fm_menu_abi_codes.h, which the generated header includes.
INCLUDE = ABI / 'include'


def request(firmware):
    """The HostGenerator writing fm_menu_abi.h for one firmware."""
    from tools.ctest.ninja import HostGenerator
    script = ABI / 'generate.py'
    outputs, inputs = runpy.run_path(str(ABI / 'ctest_generators.py'))['plan'](script, firmware)
    return HostGenerator(script, firmware, outputs, (ABI / 'ctest_generators.py', *inputs))


def includes(firmware):
    """(generated root, checked include root) for a compile outside HostBuilder."""
    from tools.ctest.ninja import HostBuilder
    return HostBuilder(ROOT).generate(request(firmware)), INCLUDE
