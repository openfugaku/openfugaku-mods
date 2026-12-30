"""Compare complete portable conversions against the Python preparation model."""

from dataclasses import dataclass
from io import BytesIO
import json
from pathlib import Path
import subprocess
from zlib import crc32

import numpy as np
import pytest
from threadpoolctl import threadpool_limits

from decomp.mods.lib.luts.tools import live_residual, prepare, prepare_model as model, synthetic_looks
from decomp.mods.lib.luts.tools.add_live_fit import HEADER, NODES
from tools.ctest.ninja import HostBuilder
from tools.ctest.run import load_checks


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[6]
MODES = ("V2", "Still shared", "Still-N", "Still-N identity", "Rank-one mono")
RECIPE_MODES = ("hardware", "residual", "still-n", "still-n", "hardware")
MATRIX_TOLERANCE = 4      # Q10 codes
POINT_TOLERANCE = 64      # U14 codes
MODE_MARGIN = .05         # ΔE00 at the actual chooser threshold


@dataclass(frozen=True)
class Comparison:
    base: int
    expected: str
    choice: str
    margin: float | None
    still_matrix: int
    still_points: int | None
    still_nodes: int | None
    host_score: tuple[float, float]
    c_score: tuple[float, float]


@pytest.fixture(scope="module")
def converter():
    check, = load_checks(ROOT, [HERE / "model-tests.json"])
    return HostBuilder(ROOT).build_check(check)


@pytest.fixture(scope="module")
def source_cubes(tmp_path_factory):
    generated = {}

    def cube(edge, name):
        if edge not in generated:
            directory = tmp_path_factory.mktemp(f"cube-{edge}")
            generated[edge] = {look: path for look, _, path in synthetic_looks.generate(directory, edge)}
        return generated[edge][name]

    return cube


def read_conversion(converter, path, kind, *, include_live=False):
    result = subprocess.run([converter, path, str(prepare.INPUTS.index(kind) + 1)],
                            capture_output=True, timeout=60, check=False)
    assert result.returncode == 0, result.stderr.decode(errors="replace")
    stream = BytesIO(result.stdout)
    for base in (100, 400):
        length, size, choice, p95, p99 = stream.readline().split()
        choice = int(choice)
        recipe = stream.read(int(length))
        blob = stream.read(int(size))
        document = json.loads(recipe)
        assert document["input"] == kind and document["base"] == "provia"
        assert document["mode"] == RECIPE_MODES[choice]
        nodes = None
        if blob:
            payload = blob[HEADER.size:]
            assert HEADER.unpack_from(blob) == (b"FML1", crc32(recipe), crc32(payload), NODES)
            assert len(payload) == NODES * 4
            nodes = np.frombuffer(payload, dtype="<u4")
        assert bool(blob) == (document["mode"] != "hardware")
        curves = document["tone_curve"]
        for curve in curves.values():
            assert curve["widths"] == list(model.WIDTHS)
            points = curve["points"]
            assert len(points) == 28 and points == sorted(points) and 0 <= points[0] <= points[-1] <= model.MAX_Y
        points = np.array(curves["combined"]["points"] if "combined" in curves else
                          [curves[channel]["points"] for channel in ("red", "green", "blue")])
        still = prepare.Candidate(document["mode"], np.array(document["matrix"]).reshape(3, 3), points, nodes)
        live = document["live"]
        live_points = np.array([live[channel] for channel in ("red", "green", "blue")])
        assert live_points.shape == (3, 28)
        assert np.all(np.diff(live_points, axis=1) >= 0)
        assert np.min(live_points) >= 0 and np.max(live_points) <= model.MAX_Y
        live_body = stream.read(HEADER.size + live_residual.BASE.size + 4 * NODES)
        assert HEADER.unpack_from(live_body) == (b"LVN1", crc32(recipe), crc32(live_body[HEADER.size:]), NODES)
        matrix = np.array(live["matrix"]).reshape(3, 3)
        codes = live_residual.BASE.unpack_from(live_body, HEADER.size)
        np.testing.assert_array_equal(matrix.ravel(), codes[:9])
        row = (base, MODES[choice], still, matrix, live_points, (float(p95), float(p99)))
        if include_live:
            nodes = np.frombuffer(live_body, "<u4", offset=HEADER.size + live_residual.BASE.size)
            row += (np.array(codes[9:]).reshape(3, 28), nodes)
        yield row
    assert not stream.read(1)


def residual_codes(nodes):
    return np.stack(((nodes >> 11) & 1023, nodes & 2047, nodes >> 21)).astype(np.int32)


def max_delta(a, b):
    return int(np.max(np.abs(a - b)))


def rendered_error(look, address_model, *candidates):
    address, scene = live_residual.sensor_scene(address_model, prepare.synthetic_samples(address_model.clip))
    basis = address_model.gamut if look.kind == "F-LOG" else model.IDENTITY
    reference = model.lab(look.apply(look.coordinates(scene, basis)))
    for candidate in candidates:
        rgb = model.flat_span(address, candidate.matrix, candidate.points, candidate.nodes, still=True)
        error = model.delta_e(reference, model.lab(rgb))
        yield np.mean(error), np.percentile(error, 99)


def mode_margin(scores, expected, actual):
    """Distance to a chooser cutoff separating two different choices."""
    tail = min(score[1] for score in scores.values())
    limit = tail + max(.5, .15 * tail)
    eligible = [name for name, (_, p99) in scores.items() if p99 <= limit]
    if actual not in eligible:
        return scores[actual][1] - limit
    expected_tail = limit - scores[expected][1]
    if expected == "V2" or actual == "V2":
        lowest = min(scores[name][0] for name in eligible)
        return min(expected_tail, abs(scores["V2"][0] - lowest - .15))
    return min(expected_tail, abs(scores[expected][0] - scores[actual][0]))


def compare(converter, path, kind, label):
    _, table, edge = prepare.read_cube(path)
    look = model.Look(kind, table, edge)
    results = []
    for base, choice, candidate, live_matrix, live_points, camera_score in read_conversion(converter, path, kind):
        address_model = model.AddressModel(base)
        scores = {}
        with threadpool_limits(limits=1, user_api="blas"):
            expected, host, live = prepare.choose(look, address_model, scores=scores)
        converted_live = prepare.Candidate("hardware", live_matrix, live_points)
        host_score, c_score, host_live_score, c_live_score = rendered_error(
            look, address_model, host, candidate, live, converted_live)
        margin = mode_margin(scores, expected, choice) if expected != choice and choice in scores else None
        still_matrix = max_delta(host.matrix, candidate.matrix)
        still_points = max_delta(host.points, candidate.points) if host.points.shape == candidate.points.shape else None
        still_nodes = (max_delta(residual_codes(host.nodes), residual_codes(candidate.nodes))
                       if host.nodes is not None and candidate.nodes is not None else None)
        matrix = max_delta(live.matrix, live_matrix)
        points = max_delta(live.points, live_points)
        print(f"{label} {kind} {edge} DR{base}: {expected}/{choice}; margin={margin}; "
              f"still matrix/points/nodes {still_matrix}/{still_points}/{still_nodes}; "
              f"live matrix/points {matrix}/{points}; "
              f"host {host_score[0]:.4f}/{host_score[1]:.4f}; C {c_score[0]:.4f}/{c_score[1]:.4f}; "
              f"C chooser p95/p99 {camera_score[0]:.4f}/{camera_score[1]:.4f}; "
              f"live host {host_live_score[0]:.4f}/{host_live_score[1]:.4f}; "
              f"live C {c_live_score[0]:.4f}/{c_live_score[1]:.4f}", flush=True)
        results.append(Comparison(base, expected, choice, margin, still_matrix, still_points, still_nodes,
                                  host_score, c_score))
    return results


def still_failures(row):
    failures = []
    prefix = f"DR{row.base}"
    if row.expected != row.choice and (row.margin is None or row.margin > MODE_MARGIN):
        failures.append(f"{prefix} host chose {row.expected}; C chose {row.choice} (margin {row.margin})")
    if row.expected == row.choice:
        if (row.still_matrix > MATRIX_TOLERANCE or row.still_points is None
                or row.still_points > POINT_TOLERANCE):
            failures.append(f"{prefix} still matrix/points delta {row.still_matrix}/{row.still_points}")
        if row.still_nodes is not None and row.still_nodes > 2:
            failures.append(f"{prefix} residual lane delta {row.still_nodes}")
    if abs(row.host_score[0] - row.c_score[0]) > .2 or abs(row.host_score[1] - row.c_score[1]) > .5:
        failures.append(f"{prefix} mean/p99 ΔE00 host {row.host_score} and C {row.c_score}")
    return failures


@pytest.mark.parametrize("kind", [
    pytest.param("F-LOG", marks=pytest.mark.slow),
    "LOG C3",
    pytest.param("REC.709", marks=pytest.mark.slow),
])
@pytest.mark.parametrize("edge", [
    17,
    pytest.param(32, marks=pytest.mark.slow),
    pytest.param(33, marks=pytest.mark.slow),
    pytest.param(65, marks=pytest.mark.slow),
])
@pytest.mark.parametrize("name", synthetic_looks.DESCRIPTIONS)
def test_converter_matches_host(converter, source_cubes, edge, kind, name):
    # Exercise all declared input transfers on each fixed synthetic table,
    # including overriding the input implied by the fixture's header.
    # The chooser selects the still recipe. The live fit takes a non-convex
    # projected path and may converge to a different solution, even when the
    # selected still recipe agrees. Report live deltas alongside still parity.
    results = compare(converter, source_cubes(edge, name), kind, name)
    failures = [failure for result in results for failure in still_failures(result)]
    assert not failures, "\n".join(failures)


def test_live_fit_matches_host_with_camera_matrix(converter, source_cubes):
    kind = "F-LOG"
    source = source_cubes(17, "Teal-orange")
    _, table, edge = prepare.read_cube(source)
    look = model.Look(kind, table, edge)
    for base, _, _, matrix, _, _, points, nodes in read_conversion(converter, source, kind, include_live=True):
        calibration = model.AddressModel(base)
        expected_points, expected_nodes = live_residual.fit(calibration, look, matrix)
        assert max_delta(points, expected_points) <= 3
        assert max_delta(residual_codes(nodes), residual_codes(expected_nodes)) <= 2
        addresses = calibration.address(prepare.synthetic_samples(calibration.clip))
        actual = model.round_code(255 * model.flat_span(addresses, matrix, points, nodes))
        expected = model.round_code(255 * model.flat_span(addresses, matrix, expected_points, expected_nodes))
        assert np.percentile(np.max(np.abs(actual - expected), axis=1), 99) <= 1
