"""Synthetic source cubes and prepared wire-format checks."""

import json
from zlib import crc32

import numpy as np
import pytest

from decomp.mods.lib.luts.tools import prepare, prepare_model, synthetic_looks
from decomp.mods.lib.luts.tools.add_live_fit import HEADER, NODES


@pytest.fixture(scope="module")
def looks(tmp_path_factory):
    directory = tmp_path_factory.mktemp("cubes")
    return {name: path for name, _, path in synthetic_looks.generate(directory)}


@pytest.mark.parametrize("name", [
    "Teal-orange", "Selective red", "Green rotation", "Bleach bypass", "Cross-process",
    "Split toning", "Red-filter B&W", "Low-chroma boost",
])
def test_dr100_reproduces_synthetic_choices(looks, name):
    _, table, size = prepare.read_cube(looks[name])
    look = prepare_model.Look("LOG C3", table, size)
    scores = {}
    winner, candidate, _ = prepare.choose(look, prepare_model.AddressModel(100), scores=scores)
    print(name, winner, scores, flush=True)
    assert winner == "Still-N"
    if name == "Red-filter B&W":
        # A calibration with address tables offers no rank-one recipe, also for a neutral table.
        assert "Rank-one mono" not in scores


def test_dr100_and_dr400_are_deterministic(looks):
    source = looks["Selective red"]
    files, choices = prepare.prepare(source, "LOG C3", "TEST")
    assert prepare.prepare(source, "LOG C3", "TEST") == (files, choices)
    assert files["TEST.JSN"] != files["TEST.JS4"]
    for recipe_ext, table_ext in (("JSN", "LUT"), ("JS4", "LU4")):
        recipe, blob = files[f"TEST.{recipe_ext}"], files[f"TEST.{table_ext}"]
        payload = blob[HEADER.size:]
        assert HEADER.unpack_from(blob) == (b"FML1", crc32(recipe), crc32(payload), NODES)
        assert len(payload) == NODES * 4
        document = json.loads(recipe)
        assert document["mode"] == "still-n"
        assert len(document["live"]["matrix"]) == 9
        for channel in ("red", "green", "blue"):
            curve = document["tone_curve"][channel]
            assert curve["widths"] == list(prepare_model.WIDTHS)
            points = curve["points"]
            assert len(points) == 28 and points == sorted(points) and 0 <= points[0] <= points[-1] <= 16383


@pytest.mark.parametrize("source", ["LUT_1D_SIZE 2", "LUT_3D_SIZE 66", "LUT_3D_SIZE 2\n0 0 0"])
def test_bad_cube_is_rejected(tmp_path, source):
    path = tmp_path / "bad.cube"
    path.write_text(source)
    with pytest.raises(ValueError):
        prepare.read_cube(path)
