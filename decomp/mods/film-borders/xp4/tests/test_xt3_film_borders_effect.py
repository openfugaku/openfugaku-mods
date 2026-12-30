"""FILM BORDERS on the X-T3 (xt3-511): the still pass on a real-size plane, through the strict A7 driver harness.

One `xpp_still_begin` run each on a flat 3120x2080 packed Y0Y1CbCr plane (Y 128, neutral chroma): BORDERS ON in the
35MM NEGATIVE style draws the orange-brown rebate and the sprocket holes at the edges and leaves the picture window
byte-identical; BORDERS OFF leaves the plane byte-identical. The expected geometry is lib/film-border's layout for this
style (border.c, FM_Border_layout, default branch), recomputed here from the plane size.

    .venv/bin/python -m pytest decomp/mods/film-borders/xp4/tests/test_xt3_film_borders_effect.py -v
"""
from pathlib import Path
import sys

import numpy as np
import pytest

from decomp.mods.lib.xpp_still.xp4.tests.xt3_still_effect_harness import (WIDTH, HEIGHT, bt601_full, flat_plane, load_linked_build,  # noqa: E402
                                                                          request_for, run_still_begin)

REQUEST = request_for('film-borders')
pytestmark = [pytest.mark.ninja_build(REQUEST), pytest.mark.slow, pytest.mark.timeout(3000)]

STYLE_35MM_NEGATIVE = 0
COUNTERS = ('borders_shots', 'borders_last_status', 'borders_last_style', 'negative_shots')
STATUS_DRAWN = 0
SOURCE = dict(y=128, cb=128, cr=128)
REBATE_RGB, HOLE_RGB = (78, 38, 14), (238, 230, 214)      # lib/film-border NEGATIVE_GROUND, NEGATIVE_HOLE
TOLERANCE = 4.0


def even(value):
    return value & ~1


def negative_layout(width, height):
    """border.c's default branch (35MM NEGATIVE and 35MM SLIDE) for a width x height window."""
    band = even(height * 85 // 1000)
    left = even(band // 5)
    hole_h, hole_w, pitch = even(band * 36 // 100), even(band * 52 // 100), even(band * 88 // 100)
    hole_y = even(band * 30 // 100 - hole_h // 2)
    span = width - 2 * left
    count = (span + pitch - hole_w) // pitch
    used = count * pitch - (pitch - hole_w)
    return dict(band=band, left=left, hole_h=hole_h, hole_w=hole_w, pitch=pitch, hole_y=hole_y,
                hole_x=even(left + (span - used) // 2), count=count)


@pytest.fixture(scope='module')
def build():
    return load_linked_build(REQUEST)


def _run(build, enabled):
    return run_still_begin(
        build, plane=flat_plane(**SOURCE), counters=COUNTERS,
        state={'borders_enabled': enabled, 'borders_style': STYLE_35MM_NEGATIVE, 'negative_enabled': 0})


def _pixel(run, x, y):
    """(Y, Cb, Cr) of the pixel (x, y) of the plane after the run."""
    plane = run['plane']
    word = plane[y, x // 2]
    return float(word[x & 1]), float(word[2]), float(word[3])


def _near(found, expected):
    return all(abs(a - b) <= TOLERANCE for a, b in zip(found, expected))


def test_35mm_negative_draws_orange_rebate_and_holes_at_the_edges(build):
    source = flat_plane(**SOURCE)
    run = _run(build, 1)
    counters = run['counters']
    assert counters['xpp_still_mains'] == 1 and counters['borders_shots'] == 1, counters
    assert counters['borders_last_status'] == STATUS_DRAWN and counters['negative_shots'] == 0, counters
    assert counters['borders_last_style'] == STYLE_35MM_NEGATIVE, counters

    g = negative_layout(WIDTH, HEIGHT)
    rebate, hole = bt601_full(*REBATE_RGB), bt601_full(*HOLE_RGB)
    assert rebate[2] > 128 + 10 and rebate[1] < 128 - 10     # orange: Cr up, Cb down
    # The rebate: top and bottom bands above the holes, the sides between them.
    for x in (0, WIDTH // 2, WIDTH - 2):
        assert _near(_pixel(run, x, 2), rebate), (x, _pixel(run, x, 2))
        assert _near(_pixel(run, x, HEIGHT - 3), rebate)
    for y in (g['band'] + 100, HEIGHT // 2, HEIGHT - g['band'] - 100):
        assert _near(_pixel(run, 2, y), rebate), (y, _pixel(run, 2, y))
        assert _near(_pixel(run, WIDTH - 4, y), rebate)
    # The sprocket holes: scanner light in both bands, one every pitch.
    for i in (0, g['count'] // 2, g['count'] - 1):
        x = g['hole_x'] + i * g['pitch'] + g['hole_w'] // 2
        assert _near(_pixel(run, x, g['hole_y'] + g['hole_h'] // 2), hole), (i, x)
        assert _near(_pixel(run, x, HEIGHT - g['hole_y'] - g['hole_h'] // 2 - 1), hole), (i, x)
        assert _near(_pixel(run, x - g['hole_w'] // 2 - 6, g['hole_y'] + g['hole_h'] // 2), rebate)  # between holes

    # The picture window is untouched, and only the border bands changed.
    left, band = g['left'], g['band']
    window = (slice(band, HEIGHT - band), slice(left // 2, (WIDTH - left) // 2))
    assert np.array_equal(run['plane'][window], source[window])
    assert not np.array_equal(run['plane'], source)


def test_off_leaves_plane_byte_identical(build):
    source = flat_plane(**SOURCE)
    run = _run(build, 0)
    assert run['counters']['xpp_still_mains'] == 1
    assert run['counters']['xpp_still_ran'] == 0
    assert run['counters']['borders_shots'] == 0
    assert run['plane'].tobytes() == source.tobytes()
