"""The chooser's model of a prepared still against the kernel that renders it."""

import ctypes as c
from pathlib import Path

import numpy as np
import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject
from decomp.mods.lib.luts.tools import prepare_model as model


ROOT = Path(__file__).resolve().parents[7]
LUT3D = ROOT / "decomp/mods/lib/lut3d"
ROWS = PAIRS = 32  # two periods of the 16x16 rank pattern on each lane


@pytest.fixture(scope="module")
def kernel(tmp_path_factory):
    source = HostObject(LUT3D / "lut3d.c", flags=("-std=c99", "-O1", "-Wall", "-Wextra", "-Werror", "-fPIC"),
                        includes=(LUT3D / "include",), optional_warnings=False)
    build = HostBuilder(ROOT, build_root=tmp_path_factory.mktemp("lut3d"))
    return c.CDLL(str(build.build_library(HostLink("lut3d", (source,)))))


def test_flat_spans_average_to_the_dithered_model(kernel):
    rng = np.random.default_rng(7)
    coords = model.grid(model.KNOTS)
    target = np.clip(coords + rng.uniform(-.5, .5, coords.shape).astype(np.float32), 0, 1)
    nodes = np.ascontiguousarray(model.pack_residual(target, coords))
    lut = (c.c_uint32 * (3 * 256 + 4))()
    knots = bytes([*range(0, 256, 16), 255] * 3)
    assert kernel.lut3d_rgb_init(lut, c.c_void_p(nodes.ctypes.data), 17, knots, 96, 192) == 0

    packed = rng.integers(0, 256, (400, 3))
    packed[:27] = [[y, cb, cr] for y in (0, 128, 255) for cb in (0, 128, 255) for cr in (0, 128, 255)]
    expected = model.add_residual(packed, nodes, dither=True)
    actual = []
    for y, cb, cr in packed:
        plane = np.tile(np.array([y, y, cb, cr], dtype=np.uint8), (ROWS, PAIRS, 1))
        for row in range(ROWS):
            start = plane.ctypes.data + row * PAIRS * 4
            kernel.lut3d_rgb_still_dither(lut, c.c_void_p(start), c.c_void_p(start + PAIRS * 4), 0, row, 0)
        # Every pixel is one of the two codes around the mean.
        assert np.all(np.ptp(plane.reshape(-1, 4), axis=0) <= 1)
        mean = plane.reshape(-1, 4).mean(axis=0)
        assert mean[0] == mean[1]
        actual.append(mean[1:])
    np.testing.assert_array_equal(np.asarray(actual), expected)
