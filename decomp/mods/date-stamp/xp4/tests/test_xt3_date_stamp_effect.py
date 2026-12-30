"""DATE STAMP on the X-T3 (xt3-511): the still pass on a real-size plane, through the strict A7 driver harness.

One `xpp_still_begin` run each on a flat 3120x2080 packed Y0Y1CbCr plane (Y 100, neutral chroma): STAMP ON, ORANGE LED,
'YY MM DD, BOTTOM RIGHT draws the date of a stubbed stock `calendar_read` (the harness replaces its code with a store of
six constant bytes and a return; the option is in run['options']). Seven-segment ink must sit at the centers of exactly
the segments of each digit of "'25 03 09" in the bottom-right corner, and nothing outside the corner changes. STAMP OFF
leaves the plane byte-identical. The layout is date-stamp/stamp.c's (metrics_for, stamp_text, stamp_draw), recomputed
here from the plane size.

    .venv/bin/python -m pytest decomp/mods/date-stamp/xp4/tests/test_xt3_date_stamp_effect.py -v
"""
from pathlib import Path
import sys

import numpy as np
import pytest

from decomp.mods.lib.xpp_still.xp4.tests.xt3_still_effect_harness import (WIDTH, HEIGHT, bt601_full, flat_plane, load_linked_build,  # noqa: E402
                                                                          request_for, run_still_begin)

REQUEST = request_for('date-stamp')
pytestmark = [pytest.mark.ninja_build(REQUEST), pytest.mark.slow, pytest.mark.timeout(3000)]

COUNTERS = ('date_stamp_shots', 'date_stamp_last_status')
STATUS_DRAWN = 0
CALENDAR = (25, 3, 9, 14, 30, 0)          # year % 100, month, day, hour, minute, second
TEXT = "'25 03 09"                        # stamp_text for 'YY MM DD
SOURCE = dict(y=100, cb=128, cr=128)
CORE_RGB = (255, 132, 18)                 # stamp.c look_of, ORANGE LED core
TOLERANCE = 4.0
DIGIT_SEGMENTS = (0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f)      # A B C D E F G = bits 0..6


def metrics(image_height):
    h = max(12, image_height * 3 // 100)
    thickness = max(2, (h + 4) // 9)
    halo = max(2, h // 14)
    return dict(height=h, width=h * 11 // 20, thickness=thickness, narrow=thickness * 2, space=h * 11 // 20 // 2,
                halo=halo, gap=max(h // 5, 2 * halo + 2), margin=h + h // 4)


def cell_width(m, char):
    return m['width'] if char.isdigit() else m['space'] if char == ' ' else m['narrow']


def segment_centers(m):
    """Pixel offset (x, y) inside a digit cell of each segment's center, A..G (stamp.c glyph, Q2 / 4)."""
    cell_q, height_q, half_q = m['width'] * 4, m['height'] * 4, m['thickness'] * 4 // 2
    top = (half_q + height_q // 2) // 2
    centers = ((cell_q // 2, half_q), (cell_q - half_q, top), (cell_q - half_q, height_q - top),
               (cell_q // 2, height_q - half_q), (half_q, height_q - top), (half_q, top), (cell_q // 2, height_q // 2))
    return [(cx // 4, cy // 4) for cx, cy in centers]


@pytest.fixture(scope='module')
def build():
    return load_linked_build(REQUEST)


def _run(build, on, calendar=CALENDAR):
    return run_still_begin(
        build, plane=flat_plane(**SOURCE), counters=COUNTERS, calendar=calendar,
        state={'date_stamp_on': on, 'date_stamp_style': 0, 'date_stamp_format': 0, 'date_stamp_corner': 0})


def _pixel(plane, x, y):
    word = plane[y, x // 2]
    return float(word[x & 1]), float(word[2]), float(word[3])


def test_on_draws_the_stubbed_date_in_the_bottom_right_corner(build):
    source = flat_plane(**SOURCE)
    run = _run(build, 1)
    counters = run['counters']
    assert counters['xpp_still_mains'] == 1 and counters['date_stamp_shots'] == 1, counters
    assert counters['date_stamp_last_status'] == STATUS_DRAWN, counters
    assert run['options']['calendar'] == CALENDAR

    m = metrics(HEIGHT)
    total = sum(cell_width(m, c) for c in TEXT) + m['gap'] * (len(TEXT) - 1)
    left = WIDTH - m['margin'] - total
    top = HEIGHT - m['margin'] - m['height']
    core, plain = bt601_full(*CORE_RGB), (100.0, 128.0, 128.0)
    centers = segment_centers(m)

    cell_left, drawn, blank = left, 0, 0
    for char in TEXT:
        if char.isdigit():
            mask = DIGIT_SEGMENTS[int(char)]
            for bit, (dx, dy) in enumerate(centers):
                found = _pixel(run['plane'], cell_left + dx, top + dy)
                if mask >> bit & 1:
                    assert all(abs(a - b) <= TOLERANCE for a, b in zip(found, core)), (char, 'ABCDEFG'[bit], found)
                    drawn += 1
                else:
                    assert found == plain, (char, 'ABCDEFG'[bit], found)
                    blank += 1
        cell_left += cell_width(m, char) + m['gap']
    assert drawn > 20 and blank > 5, (drawn, blank)

    # Nothing outside the stamp's box (the text, its halo) changed.
    x0, x1 = left - m['halo'], left + total + m['halo']
    y0, y1 = top - m['halo'], top + m['height'] + m['halo']
    outside = np.ones(source.shape[:2], dtype=bool)
    outside[y0:y1, x0 // 2:(x1 + 1) // 2] = False
    assert np.array_equal(run['plane'][outside], source[outside])
    assert not np.array_equal(run['plane'][y0:y1, x0 // 2:(x1 + 1) // 2], source[y0:y1, x0 // 2:(x1 + 1) // 2])
    # The stamp is in the bottom-right corner.
    assert x0 > WIDTH * 3 // 4 and y0 > HEIGHT * 3 // 4


def test_off_leaves_plane_byte_identical(build):
    source = flat_plane(**SOURCE)
    run = _run(build, 0)
    assert run['counters']['xpp_still_mains'] == 1
    assert run['counters']['xpp_still_ran'] == 0
    assert run['counters']['date_stamp_shots'] == 0
    assert run['plane'].tobytes() == source.tobytes()
