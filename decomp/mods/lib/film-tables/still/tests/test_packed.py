"""packed.c on the host: every packed table the generator writes unpacks to the very words it packed."""
import ctypes as ct
import importlib.util
from pathlib import Path

import numpy as np
import pytest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
LZ4 = ROOT / 'decomp/mods/lib/lz4'
from tools.ctest.ninja import HostBuilder, HostLink, HostObject  # noqa: E402

spec = importlib.util.spec_from_file_location('film_tables_generate', HERE.parent / 'generate.py')
generate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generate)
NODES = 17 ** 3


@pytest.fixture(scope='module')
def unpack():
    flags, includes = ('-fPIC', '-O2', '-Wall', '-Wextra', '-Werror'), (HERE.parent, LZ4 / 'include', LZ4)
    objects = (HostObject(HERE.parent / 'packed.c', flags, includes, optional_warnings=False),
               HostObject(LZ4 / 'encoder.c', ('-fPIC', '-O2'), includes, optional_warnings=False))
    dll = ct.CDLL(str(HostBuilder(ROOT, cc='cc').build_library(HostLink('film_tables_packed', objects))))

    def run(packed):
        scratch, out = (ct.c_ubyte * (6 * NODES))(), (ct.c_uint * NODES)()
        status = dll.film_tables_unpack(packed, len(packed), scratch, out)
        return status, np.frombuffer(out, np.uint32)
    return run


def shipped():
    for body in ('xe2s-111', 'xe2-411', 'x70-110'):
        for film, (words, order, _, _, _) in generate.tables(['film-sims'], body).items():
            if words.size and order in generate.SRGB_ORDERS:
                yield f'{body}-{film}', words


@pytest.mark.parametrize('name, words', [('test-shift', generate.test_shift()), ('identity', generate.identity()),
                                         ('extremes', np.tile(np.array([0, 0xffffffff], np.uint32), NODES)[:NODES]),
                                         *shipped()])
def test_unpack_is_byte_identical(unpack, name, words):
    status, out = unpack(generate.pack(words))
    assert status == 0 and np.array_equal(out, words), name


def test_a_truncated_table_refuses(unpack):
    assert unpack(generate.pack(generate.test_shift())[:-8])[0] == -22
