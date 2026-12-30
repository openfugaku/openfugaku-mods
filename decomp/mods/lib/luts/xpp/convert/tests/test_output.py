"""Compare the C writer and scorer with the host's recipe and span models."""

import ctypes as c
from pathlib import Path
from zlib import crc32

import numpy as np
import pytest

from tools.ctest.ninja import HostBuilder, HostLink, HostObject
from decomp.mods.lib.luts.tools import prepare, prepare_model as model


CONVERT = Path(__file__).resolve().parents[1]
ROOT = CONVERT.parents[5]


class Candidate(c.Structure):
    _fields_ = [
        ("mode", c.c_int),
        ("channels", c.c_uint8),
        ("matrix", c.c_int16 * 9),
        ("points", (c.c_uint16 * 28) * 3),
        ("nodes", c.POINTER(c.c_uint32)),
    ]


@pytest.fixture(scope="module")
def writer(tmp_path_factory):
    build = HostBuilder(ROOT, build_root=tmp_path_factory.mktemp("lut-output"))

    def source(name):
        return HostObject(CONVERT / name, (
            "-O2", "-ffp-contract=off", "-fno-math-errno", "-fPIC",
            "-Wall", "-Wextra", "-Werror",
        ), includes=(CONVERT.parent / "include",))

    library = c.CDLL(str(build.build_library(HostLink(
        "lut-output", (source("fit.c"), source("output.c")), libraries=("-lm",),
    ))))
    library.FM_Lut_encodeRecipe.argtypes = (
        c.c_char_p, c.c_char_p, c.c_int, c.POINTER(Candidate), c.POINTER(Candidate),
    )
    library.FM_Lut_encodeRecipe.restype = c.c_uint
    library.FM_Lut_companionHeader.argtypes = (c.c_void_p, c.c_uint32, c.c_uint32)
    library.FM_Lut_packResidual.argtypes = (c.POINTER(c.c_float), c.POINTER(c.c_float))
    library.FM_Lut_packResidual.restype = c.c_uint32
    library.FM_Lut_render.argtypes = (c.POINTER(Candidate), c.POINTER(c.c_uint16), c.POINTER(c.c_double))
    library.FM_Lut_deltaE.argtypes = (c.POINTER(c.c_double), c.POINTER(c.c_double))
    library.FM_Lut_deltaE.restype = c.c_double
    return library


def c_candidate(candidate, mode):
    matrix = tuple(int(value) for value in candidate.matrix.ravel())
    points = [tuple(int(value) for value in row) for row in np.atleast_2d(candidate.points)]
    nodes = (candidate.nodes.ctypes.data_as(c.POINTER(c.c_uint32))
             if candidate.nodes is not None else None)
    converted = Candidate(mode, len(points), matrix, nodes=nodes)
    for i, row in enumerate(points):
        converted.points[i][:] = row
    return converted


@pytest.mark.parametrize(("mode", "channels"), [(0, 3), (0, 1), (1, 1), (2, 3)])
def test_recipe_and_render(writer, mode, channels):
    rng = np.random.default_rng(42)
    coords = model.grid(model.KNOTS)
    target = np.clip(coords + rng.uniform(-.3, .3, coords.shape).astype(np.float32), 0, 1)
    nodes = model.pack_residual(target, coords) if mode else None
    if mode:
        result = np.array([writer.FM_Lut_packResidual((c.c_float * 3)(*rgb), (c.c_float * 3)(*src))
                           for rgb, src in zip(target, coords, strict=True)])
        np.testing.assert_array_equal(result, nodes)
    matrix = np.array([[1091, 84, -151], [-134, 1170, -12], [188, 7, 829]])
    points = np.sort(rng.integers(0, 16384, (3, 28)), axis=-1)
    still = prepare.Candidate(("hardware", "residual", "still-n")[mode],
                              matrix, points if channels == 3 else points[0], nodes)
    live = prepare.Candidate("hardware", matrix, points)
    c_still, c_live = c_candidate(still, mode), c_candidate(live, 0)
    title = 'Escaped "path"\\'
    recipe, companion = prepare.encode_recipe(title, "F-LOG", still, live)
    buf = c.create_string_buffer(2048)
    length = writer.FM_Lut_encodeRecipe(buf, title.encode(), 1, c.byref(c_still), c.byref(c_live))
    assert length == len(recipe)
    assert buf.value == recipe
    if companion is not None:
        header = c.create_string_buffer(16)
        writer.FM_Lut_companionHeader(header, crc32(recipe), crc32(nodes.tobytes()))
        assert header.raw == companion[:16]
    address = rng.integers(0, 4096, (4096, 3))
    expected = model.flat_span(address, matrix, still.points, nodes, still=True)
    output = (c.c_double * 3)()
    actual = []
    for row in address:
        writer.FM_Lut_render(c.byref(c_still), (c.c_uint16 * 3)(*row), output)
        actual.append(output[:])

    # BLAS implementations may evaluate the dot product in ycc in a
    # different order. A last-bit difference can nudge a half-code through
    # nearest-even, with propagation into residual interpolation. Check exact
    # span equality away from that specific boundary.
    codes = model.mix_address(address, matrix)
    u14 = np.column_stack([model.curve_table(points)[codes[:, i]]
                           for i, points in enumerate(np.broadcast_to(still.points, (3, 28)))])
    ycc = model.ycc(model.round_code(u14 * (255 / model.MAX_Y)))
    ties = np.any(np.abs(ycc % 1 - .5) < 1e-12, axis=1)
    # A residual candidate is scored by its dithered mean, which is not a whole code.
    np.testing.assert_allclose(np.asarray(actual)[~ties], expected[~ties], rtol=0, atol=1e-12)


def test_delta_e(writer):
    rng = np.random.default_rng(20261206)
    first, second = [model.lab(rng.random((4096, 3))) for _ in range(2)]
    expected = model.delta_e(first, second)
    output = [writer.FM_Lut_deltaE((c.c_double * 3)(*a), (c.c_double * 3)(*b))
              for a, b in zip(first, second, strict=True)]
    np.testing.assert_allclose(output, expected, rtol=0, atol=1e-8)
