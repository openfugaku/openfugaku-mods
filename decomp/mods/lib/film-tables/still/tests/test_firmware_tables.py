"""firmware_tables: the X100VI's RGB tables and extended color banks, and the tables they give each body."""
import hashlib

import numpy as np
import pytest

from decomp.mods.lib.film_tables.still import firmware_tables, generate

def test_axis_of_a_rotation_points_at_its_hue():
    for hue in (0, 37, 101.4, 225, 330):
        t = np.radians(hue)
        c, s = np.sin(t), -np.cos(t)
        assert firmware_tables.axis_hue([512 * c, -512 * s, 512 * s, 512 * c]) == pytest.approx(hue % 360)


IDENTITY = dict(mode=0, knots_a=[0, 0, 0], knots_b=[0, 0], group_a=[0, 0, 0, 0, 256, 256, 256, 256],
                group_b=[0, 0, 0, 256, 256, 256])
NOSTALGIC = IDENTITY | dict(matrix=[502, -101, 101, 502], window=dict(v4=181, v5=274, v6=-96),
                 knots_a=[0, 40, 200], group_a=[0, -475, -267, 0, 256, 256, 223, 14], knots_b=[30, 100])
BLEACH = IDENTITY | dict(mode=2, matrix=[387, -336, 336, 387], window=dict(v4=108, v5=108, v6=32),
              knots_a=[100, 150, 200], knots_b=[16, 80], group_b=[0, -1020, 0, 256, 319, 0])


def test_factory_groups_are_continuous_slope_intercept_bands():
    acros = ([57, 150, 208], [-1149, 0, 0, 1394, 256, 0, 0, -1133], 4)
    for knots, group, n in ((NOSTALGIC['knots_a'], NOSTALGIC['group_a'], 4),
                            (BLEACH['knots_b'], BLEACH['group_b'], 3), acros):
        k = np.array(knots, float)
        left = firmware_tables.bands(knots, group[:n], group[n:], k - 1e-9)
        assert firmware_tables.bands(knots, group[:n], group[n:], k) == pytest.approx(left, abs=1 / 256)


def test_the_window_comes_from_the_preset():
    axis, below, above = firmware_tables.window(NOSTALGIC)
    assert axis == pytest.approx(101.4, abs=0.05)
    assert (below, above) == pytest.approx((105.5, 69.7), abs=0.1)
    assert firmware_tables.window(BLEACH)[0] == pytest.approx(131.0, abs=0.05)


def test_the_bank_scales_chroma_on_the_axis_and_keeps_its_direction():
    y = np.array([90.0, 220.0, 90.0])
    t = np.radians([101.4, 101.4, 101.4 + 180])
    cb, cr = 40 * np.cos(t), 40 * np.sin(t)
    ob, orr = firmware_tables.bank_stage(NOSTALGIC, y, cb, cr)
    a90 = (223 - 267 * 90 / 256) / 256
    assert np.hypot(ob, orr)[:2] == pytest.approx([40 * (1 - 96 / 256 * a90), 40 * (1 - 96 / 256 * 14 / 256)])
    assert np.hypot(ob[2], orr[2]) == pytest.approx(40)            # opposite hue is outside the window
    assert np.allclose(np.arctan2(orr, ob), np.arctan2(cr, cb))
    assert firmware_tables.bank_stage(NOSTALGIC, y, np.zeros(3), np.zeros(3))[0] == pytest.approx(np.zeros(3))
    tb = np.radians(131.0)
    ob, orr = firmware_tables.bank_stage(BLEACH, np.array([120.0]), np.array([40 * np.cos(tb)]), np.array([40 * np.sin(tb)]))
    assert np.hypot(ob, orr) == pytest.approx(40 * (1 + 32 / 256 * (319 - 1020 * 40 / 256) / 256))


class Image:
    """A firmware image whose every 3D table swaps red and blue: node (r, g, b), R fastest, holds (b, g, r)."""
    def read(self, address, size):
        assert (address - firmware_tables.TABLES) % firmware_tables.TABLE_BYTES == 0 and size == firmware_tables.TABLE_BYTES
        n = np.r_[firmware_tables.TABLE_NODES, 0]
        b, g, r = np.meshgrid(n, n, n, indexing='ij')
        return np.stack([b, g, r, np.zeros_like(r)], -1).astype('<u2').tobytes()


def test_rgb_table_reads_red_fastest_on_the_8_bit_scale():
    rgb = np.array([[10.0, 100.0, 200.0], [0.0, 0.0, 0.0], [255.0, 128.0, 3.5]])
    assert np.allclose(firmware_tables.rgb_table(Image(), 2)(rgb), rgb[:, ::-1], atol=1e-9)


def test_bank_scales_chroma_on_its_axis_and_keeps_luma():
    p = dict(mode=0, knots_a=[0, 40, 200], knots_b=[0, 0], matrix=[502, -101, 101, 502],
             window=dict(v4=181, v5=274, v6=-96), group_a=[0, -475, -267, 0, 256, 256, 223, 14],
             group_b=[0, 0, 0, 256, 256, 256])
    t = np.radians(101.4)
    ycc = np.array([[90.0, 128 + 40 * np.cos(t), 128 + 40 * np.sin(t)], [90.0, 128.0, 128.0]])
    out = firmware_tables.bank(p)(ycc)
    assert out[:, 0] == pytest.approx(ycc[:, 0]) and out[1] == pytest.approx(ycc[1])
    assert np.hypot(out[0, 1] - 128, out[0, 2] - 128) < 40


def test_ycc_table_round_trips_through_the_identity():
    ycc = np.array([[90.0, 140.0, 110.0], [200.0, 128.0, 128.0], [30.0, 120.0, 135.0]])
    assert np.allclose(firmware_tables.ycc_table(lambda rgb: rgb)(ycc), ycc, atol=1e-9)


def test_ycc_table_keeps_a_color_outside_the_cube_where_the_table_does_nothing():
    ycc = np.array([[128.0, 250.0, 128.0]])      # blue past the cube
    assert np.allclose(firmware_tables.ycc_table(lambda rgb: rgb)(ycc), ycc, atol=1e-9)


# SHA-256 of (three curves as '<u2' padded to whole words, if any) then the node words as '<u4': the tables that shipped
# as files until the build computed them. The X-E2, X70 and X-T10 give the X-E2S's.
TABLES = {15: '2c79f6f2ba009a12df6c53c9e3b0ac626f936482fe7d3dd662e7e39b1e7b0627',
          16: '0adb4b4ae8978a2cbcce96ae07e60235e81ea65268e8026312316ff1db030f84',
          17: '5c43e1cd659bae19c18df6dd2ee526c94dfadbedc3d43859c43abea23c3b0a64',
          18: 'a8dff0dd3a3727797112209901001adbfb0505b11e7c976b6c485639e9b0ecad'}


@pytest.mark.parametrize('body', ('xe2s-111', 'xe2-411', 'x70-110', 'xt10-131'))
def test_a_body_computes_its_tables_from_the_update_files(body):
    assert not generate.sources(body) and generate.computed(body) == sorted(firmware_tables.FILMS) == sorted(TABLES)
    for film, (words, order, levels, grid, curves) in generate.tables(['film-sims'], body).items():
        raw = words.astype('<u4').tobytes()
        assert (levels, grid) == ((), 17) and order == ('curves-then-table' if film in (15, 17) else 'color-then-table')
        if curves is not None:
            samples, bank = curves
            assert samples.shape == (3, generate.CURVE_SAMPLES) and (bank is not None) == (film == 17)
            raw = samples.astype('<u2').tobytes() + bytes(2) + raw
        assert hashlib.sha256(raw).hexdigest() == TABLES[film]
