"""Verify that the optional LV-N export stays independent of the still pair."""

import json
from zlib import crc32

import numpy as np
import pytest

from decomp.mods.lib.luts.tools import live_residual, prepare, prepare_model, synthetic_looks
from decomp.mods.lib.luts.tools.add_live_fit import HEADER, NODES


def test_optional_companions_are_bound_to_their_base(tmp_path):
    source = next(path for name, _, path in synthetic_looks.generate(tmp_path)
                  if name == "Teal-orange")
    default, choices = prepare.prepare(source, "LOG C3", "TEAL", include_live_residual=False)
    extended, extended_choices = prepare.prepare(source, "LOG C3", "TEAL")
    assert extended_choices == choices
    assert {name: extended[name] for name in default} == default
    assert extended.keys() - default.keys() == {"TEAL.LVN", "TEAL.LV4"}
    assert extended["TEAL.LVN"] != extended["TEAL.LV4"]
    for recipe_ext, live_ext in (("JSN", "LVN"), ("JS4", "LV4")):
        recipe = default[f"TEAL.{recipe_ext}"]
        companion = extended[f"TEAL.{live_ext}"]
        body = companion[HEADER.size:]
        assert HEADER.unpack_from(companion) == (b"LVN1", crc32(recipe), crc32(body), NODES)
        assert len(body) == live_residual.BASE.size + 4 * NODES
        assert body[live_residual.BASE.size - 2:live_residual.BASE.size] == b"\0\0"
        matrix_and_points = live_residual.BASE.unpack_from(body)
        assert list(matrix_and_points[:9]) == json.loads(recipe)["live"]["matrix"]
        points = np.reshape(matrix_and_points[9:], (3, 28))
        assert np.all(np.diff(points, axis=1) >= 0)
        assert np.all((0 <= points) & (points <= prepare_model.MAX_Y))
        nodes = np.frombuffer(body[live_residual.BASE.size:], "<u4")
        assert np.unique(nodes).size > 1


@pytest.mark.parametrize("kind", prepare.INPUTS)
def test_analytic_continuation_inverts_input_transfer(kind):
    linear = np.array([0, .0001, .003, .01, .02, .10, .18, .5, 1.0])
    np.testing.assert_allclose(live_residual.decode_input(kind, prepare_model.encode(kind, linear)),
                               linear, atol=1e-12)


@pytest.mark.parametrize("base", [100, 400])
def test_neutral_inverse_returns_the_address(base):
    calibration = prepare_model.AddressModel(base)
    linear = np.broadcast_to(np.linspace(.01, .9, 33)[:, None], (33, 3)) * calibration.clip
    codes = calibration.neutral_address(linear)
    inverse = live_residual.neutral_scene(calibration, codes)
    np.testing.assert_allclose(calibration.neutral_address(inverse), codes, atol=.02)


@pytest.mark.parametrize("base", [100, 400])
def test_tables_invert_each_other(base):
    calibration = prepare_model.AddressModel(base)
    levels = np.geomspace(.015, calibration.clip.min(), 40)[:, None]
    for tint in ([1, 1, 1], [1, .8, .65], [.7, 1, .75], [.75, .85, 1]):
        scene = levels * tint
        address = calibration.address(scene)
        back = live_residual.scene_from_address(calibration, address)
        # A clipped address has no unique scene; the inverse returns one at the clip.
        recorded = np.all(address < prepare_model.NATIVE_CODES - 1, axis=1)
        assert recorded.sum() >= 35
        np.testing.assert_array_less(np.abs(np.log2(back / scene))[recorded], .15)
    neutral = np.repeat(levels, 3, axis=1)
    np.testing.assert_allclose(calibration.address(neutral), calibration.neutral_address(neutral), atol=35)
