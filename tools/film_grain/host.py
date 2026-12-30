"""Compile the maintained C engine (exr2/grain.c and store.c) on the host, without firmware."""
import ctypes
from pathlib import Path

import numpy as np

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[2]
LAW_LARGE_TAPS = (48, 28, 12, 256)      # the X100VI's own (grain_shared.h GRAIN_X100VI_LARGE_K0..K2)


class Engine:
    def __init__(self, source=None):
        """source: text to compile instead of the maintained exr2/grain.c."""
        library_source = ROOT / 'decomp/mods/lib/grain'
        inputs = [HostHeader('x70mod.h', '/* The host has no stock imports; one core, so placement and the core-1 records are empty. */\n'
                                           '#define X70_SHARED\n#define FM_CROSS_CORE\n#define FM_CROSS_CORE_LINE 32u\n'
                                           + ''.join(f'#define {name}(...) _Static_assert(1, "")\n' for name in
                                                     ('FM_CORE1_INPUT', 'FM_CORE1_OUTPUT', 'FM_CORE1_PRIVATE',
                                                      'FM_CORE1_CODE', 'FM_CORE1_DISPATCH')))]
        if source is not None:
            inputs.append(HostHeader('exr2/grain.c', source))
        adapter = HostObject(
            Path(__file__).with_name('host.c'),
            flags=('-fPIC', '-O2', '-Wno-int-to-pointer-cast', '-Wno-pointer-to-int-cast'),
            includes=(*inputs, library_source, library_source / 'include',
                      library_source.parent / 'spare-memory/include', library_source.parent / 'memory/include',
                      library_source.parent / 'core1-caches/include',
                      library_source.parent / 'caches/include', library_source.parent / 'core-jobs/include',
                      library_source.parent / 'core-jobs/handshake/include'),
            optional_warnings=False,
        )
        library = HostBuilder(ROOT, cc='cc').build_library(
            HostLink('grain', (adapter,)))
        self.lib = ctypes.CDLL(str(library))
        self.lib.host_apply.argtypes = [ctypes.c_void_p] + [ctypes.c_uint] * 11
        self.lib.host_apply.restype = None
        self.lib.host_shot_done.argtypes = []
        self.lib.host_large_taps.argtypes = [ctypes.c_int] * 3 + [ctypes.c_uint]
        self.lib.host_large_taps.restype = None
        # Every Engine loads the same library: drop the store and the taps an earlier Engine left.
        self.lib.x70_grain_release()
        self.large_taps(LAW_LARGE_TAPS)

    def large_taps(self, taps):
        """LARGE's 28 mm taps and gain from now on: k0, k1, k2, gain, as a target's grain_large_taps lists them."""
        self.lib.host_large_taps(*taps)

    def shot_done(self):
        """After a shot: LARGE's store is rebuilt from the shot's seed, which the next apply reads."""
        self.lib.host_shot_done()

    def apply(self, data, width, strength, size, *, seed=1234, first=0, lane=0, pairs=64, zoom=0, pair=0):
        """zoom: Q12 teleconverter zoom as x70_grain_prepare takes it (0 or 4096 at 28 mm); pair: SMALL grain beside
        LARGE (x70_grain_run.pair)."""
        out = np.array(data, dtype=np.uint8, copy=True, order='C')
        self.lib.host_apply(out.ctypes.data, out.shape[1], width, first, len(out),
                            strength, size, seed, pairs, lane, zoom, pair)
        return out
