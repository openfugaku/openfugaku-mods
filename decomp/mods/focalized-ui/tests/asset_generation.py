"""Target asset generation for host layouts and isolated adapter probes."""
import importlib
from pathlib import Path

gen_assets = importlib.import_module('decomp.mods.focalized-ui.gen_assets')
from tools.ctest.ninja import HostGeneratedSource, HostGenerator
from tools.firmware_registry import load as load_firmware
from tools import stock_facts


MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]


def host_asset_generator():
    """Declare the one generated C asset table needed by host layouts."""
    firmware = 'x70-110'
    entry = load_firmware(firmware)
    return HostGenerator(
        MOD / 'gen_assets.py', firmware, (gen_assets.OUTPUT, 'resources.h'),
        inputs=(
            MOD / 'assets' / 'x70-110.json',
            MOD / 'assets' / 'resources-x70-110.json',
            MOD / 'assets' / 'implementation.c.in',
            MOD.parent / 'lib/focal/components/include/focal_list_page.h',
            ROOT / 'decomp/mods/lib/resources/stock_choice_inputs.py',
            stock_facts.firmware_file(entry, 'facts.json'),
        ),
    )


def host_asset_source():
    """Use the host Ninja graph's shared generated source and header."""
    generator = host_asset_generator()
    return HostGeneratedSource(generator, gen_assets.OUTPUT)
