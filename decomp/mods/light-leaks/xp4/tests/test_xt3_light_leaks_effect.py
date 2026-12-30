"""LIGHT LEAKS on the X-T3 (xt3-511): the still pass on a real-size plane, through the strict A7 driver harness.

One `xpp_still_begin` run each on a flat 3120x2080 packed Y0Y1CbCr plane (Y 100, neutral chroma): STRONG WARM lights a
glow that enters from an edge and raises Cr, as bright as the X70's (lib/light-leaks' plan and per-pixel light); OFF leaves the plane byte-identical. The test sets the shot's seed
(light_leaks_seed_override).
About one seed in six draws no leak (status 2): the test takes the first of a fixed list that draws one, and every run
is deterministic.

    .venv/bin/python -m pytest decomp/mods/light-leaks/xp4/tests/test_xt3_light_leaks_effect.py -v
"""
from pathlib import Path
import sys

import numpy as np
import pytest

from decomp.mods.lib.xpp_still.xp4.tests.xt3_still_effect_harness import (WIDTH, HEIGHT, flat_plane, load_linked_build, plane_chroma,  # noqa: E402
                                                                          plane_y, request_for, run_still_begin)

REQUEST = request_for('light-leaks')
pytestmark = [pytest.mark.ninja_build(REQUEST), pytest.mark.slow, pytest.mark.timeout(3000)]

LEAK_STRONG, COLOR_WARM = 2, 0
COUNTERS = ('light_leaks_shots', 'light_leaks_last_status', 'light_leaks_last_blobs', 'light_leaks_last_tiles')
STATUS_APPLIED, STATUS_NO_LEAK = 0, 2
SEEDS = (0xf2713e8a, 0x2345, 0x6789)      # the fixed list the first seed drawing a leak is taken from
SOURCE_Y, SOURCE_CHROMA = 100, 128
X70_SEED_TILES, X70_SEED_EXTREMES = 71, (120, -45, 27)    # lib/light-leaks' host model for the first seed


@pytest.fixture(scope='module')
def build():
    return load_linked_build(REQUEST)


def _run(build, level, seed):
    return run_still_begin(
        build, plane=flat_plane(y=SOURCE_Y, cb=SOURCE_CHROMA, cr=SOURCE_CHROMA), counters=COUNTERS,
        elapsed_ms=0x1000,
        state={'light_leaks_seed_override': seed, 'light_leaks_level': level, 'light_leaks_color': COLOR_WARM, 'light_leaks_expired': 0})


def test_strong_warm_glows_from_an_edge_and_raises_cr(build):
    for seed in SEEDS:
        run = _run(build, LEAK_STRONG, seed)
        if run['counters']['light_leaks_last_status'] != STATUS_NO_LEAK:
            break
    counters = run['counters']
    assert counters['xpp_still_mains'] == 1 and counters['light_leaks_shots'] == 1, counters
    assert counters['light_leaks_last_status'] == STATUS_APPLIED, (counters, SEEDS)
    assert counters['light_leaks_last_blobs'] >= 1, counters

    source = flat_plane(y=SOURCE_Y, cb=SOURCE_CHROMA, cr=SOURCE_CHROMA)
    before_y, after_y = plane_y(source).astype(np.int32), plane_y(run['plane']).astype(np.int32)
    before_cb, before_cr = (c.astype(np.int32) for c in plane_chroma(source))
    after_cb, after_cr = (c.astype(np.int32) for c in plane_chroma(run['plane']))
    lit = (after_y != before_y) | (after_cr != before_cr)
    assert lit.mean() > 0.005, lit.mean()
    assert lit.mean() < 0.9, 'a leak is a glow, not a wash'
    assert (after_y[lit] > before_y[lit]).mean() > 0.8                     # light added
    # The X70's look (lib/light-leaks x70_leak_plan_draw, exact per-pixel light). What the library guarantees for
    # STRONG: every leak's strength is 190..256 (Q8), its center at most 300/4096 of a side outside the frame, its
    # across-edge radius at least 256/2100 of a side (a corner's at least 256/1300), so the brightest in-frame pixel is
    # at a squared radius <= 0.36 (glow smoothstep(0.64) = 0.70). The dimmest core color there is WARM's orange to
    # red ramp (Y 152, 95, 62; 114 at d^2 0.36), so the light is >= 0.70 * 190/256 * 114 = 60 codes of luma,
    # screened over Y = 100 by (255 - 100) / 256: dY >= 36. The host model over 20000 seeds (312 x 208, Y = 100) gives
    # a smallest peak of 35 codes, so the bound below is 30. The old X100F random model peaked at ~7 codes for its
    # faintest STRONG draws.
    d_cr, d_cb, d_y = (after_cr - before_cr)[lit], (after_cb - before_cb)[lit], (after_y - before_y)[lit]
    assert d_cr.mean() > 0 and d_cb.mean() < 0, (d_cr.mean(), d_cb.mean())          # warm: Cr up, Cb down
    assert (d_cr >= 0).mean() > 0.95 and (d_cb <= 0).mean() > 0.95
    assert d_y.max() >= 30, d_y.max()
    # The seed is fixed (the first in SEEDS that draws a leak: 0xf2713e8a, one
    # leak of strength 250/256). The host model of lib/light-leaks (x70_leak_apply on a flat 3120 x 2080 Y 100 plane)
    # gives a peak dY of +120, Cb down to -45 and Cr up to +27, on 3.2% of the pixels by more than 5 codes: the X70's
    # bytes, so the pass gives the same extremes.
    assert (counters['light_leaks_last_blobs'], counters['light_leaks_last_tiles']) == (1, X70_SEED_TILES), counters
    assert (d_y.max(), d_cb.min(), d_cr.max()) == X70_SEED_EXTREMES, (d_y.max(), d_cb.min(), d_cr.max())
    assert 0.025 < ((after_y - before_y) > 5).mean() < 0.04
    # The glow enters from an edge or a corner: lit pixels touch the border band of the frame.
    band_x, band_y = WIDTH // 20, HEIGHT // 20
    edge = np.zeros_like(lit)
    edge[:band_y, :] = edge[-band_y:, :] = True
    edge[:, :band_x] = edge[:, -band_x:] = True
    assert (lit & edge).any(), 'no lit pixel in the border band'


def test_off_leaves_plane_byte_identical(build):
    source = flat_plane(y=SOURCE_Y, cb=SOURCE_CHROMA, cr=SOURCE_CHROMA)
    run = _run(build, 0, SEEDS[0])
    assert run['counters']['xpp_still_mains'] == 1
    assert run['counters']['xpp_still_ran'] == 0
    assert run['counters']['light_leaks_shots'] == 0
    assert run['plane'].tobytes() == source.tobytes()
