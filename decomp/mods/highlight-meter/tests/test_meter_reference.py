"""Host reference compiled from the reviewed GR ledger C, never ARM execution."""
import ctypes
from pathlib import Path

from decomp.mods.highlight_meter.tests.meter_reference_sources import EXTENTS, FIRMWARE, FUNCTIONS, OUTPUTS, ledger_sources
from tools.ctest.ninja import HostBuilder, HostGeneratedSource, HostGenerator, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[4]
GENERATOR = Path(__file__).with_name('meter_reference_sources.py')
FLAGS = ('-fPIC', '-O0', '-ffp-contract=off')


class GrReference:
    def __init__(self):
        self._libraries = {}
        plan = HostGenerator(GENERATOR, FIRMWARE, OUTPUTS, ledger_sources())
        builder = HostBuilder(ROOT, cc='cc')
        for extent in EXTENTS:
            sources = (*(f'{extent}/{name}.c' for name in FUNCTIONS), 'adapter.c')
            objects = tuple(HostObject(HostGeneratedSource(plan, name), FLAGS, optional_warnings=False)
                            for name in sources)
            library = builder.build_library(HostLink(f'gr-meter-reference-{extent}', objects))
            lib = ctypes.CDLL(str(library))
            lib.reference_meter.argtypes = (ctypes.POINTER(ctypes.c_float),
                                            ctypes.c_float, ctypes.c_float)
            lib.reference_meter.restype = ctypes.c_float
            self._libraries[extent] = lib

    def meter(self, grid, baseline=500, origin=500, extent=16):
        baseline = ctypes.c_int16(baseline).value
        relative = [(value - baseline) / 100 for value in grid]
        if extent == 64:
            relative = [relative[(y // 4) * 16 + x // 4] for y in range(64) for x in range(64)]
        values = (ctypes.c_float * len(relative))(*relative)
        result = self._libraries[extent].reference_meter(values, baseline, origin)
        result = min(32767, max(-32768, result))
        return int(result + (0.5 if result >= 0 else -0.5))


def gr_cases():
    yield 'uniform', [500] * 256
    for name, cells, base, peak in (
        ('central-2pct', (102, 103, 104, 119, 120), 500, 1100),
        ('edge-2pct', (0, 1, 2, 16, 17), 500, 1100),
        ('bright-20pct', range(52), 500, 1000),
        ('dark-lamp', (119,), 100, 1000),
        ('sun-cell', (119,), 500, 3000),
    ):
        grid = [base] * 256
        for cell in cells:
            grid[cell] = peak
        yield name, grid
