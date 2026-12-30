"""The film stage's hook arithmetic and live/still recipe isolation on the X-T30 II's recipes, without a mod build."""
from pathlib import Path
import subprocess
import sys

import pytest

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
LIBS = LIB.parents[2]
ROOT = LIBS.parents[2]


def test_added_film_stages_and_interleaved_builds():
    if sys.platform != 'linux':
        pytest.skip('Linux host harness')
    includes = (
        HostHeader('x70mod.h', ''),
        HostHeader('fm_hook.h', '''
#define FM_HOOK_ENTRY_ARGS(symbol, handler) struct handler##_hook
#define FM_ENTRY_ARGS_STOCK(handler, type) ((type *)test_stock_##handler)
unsigned int test_stock_film_matrix_hook(unsigned int, unsigned int);
unsigned int test_stock_film_curve_hook(unsigned int, unsigned int, unsigned int, unsigned int);
unsigned int test_stock_film_luma_hook(unsigned int, unsigned int);
'''),
        LIB / 'include',
        LIB.parent / 'include',
        LIBS / 'film-engine/include',
        LIBS / 'films/picker/include/xt30ii-204',
        LIBS / 'film-recipe/include',
        LIBS / 'event/include',
        LIBS / 'still-passes/include',
    )
    flags = ('-std=gnu11', '-O2', '-fno-strict-aliasing', '-fno-pie', '-no-pie', '-include', 'fm_event_host.h',
             '-Wno-int-to-pointer-cast', '-Wno-pointer-to-int-cast')
    objects = tuple(HostObject(source, flags, includes, optional_warnings=False) for source in (
        LIB / 'tests/curve_channels_check.c',
        LIB / 'processing.c',
        LIB / 'curve-channels/curve.c',
        LIBS / 'films/picker/xt30ii-204/films.generated.c',
        LIBS / 'film-recipe/film_recipe.c',
        LIBS / 'event/dispatch.c',
    ))
    executable = HostBuilder(ROOT).build_check(
        HostLink('film_class_latches_curve_channels', objects, flags=('-no-pie',)))
    subprocess.run([str(executable)], check=True)
