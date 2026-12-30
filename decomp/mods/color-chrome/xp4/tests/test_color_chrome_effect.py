"""Armv7aDriverHarness effect tests for COLOR CHROME FX BLUE on X-T3 (xt3-511).

The shared still-pass harness drives the hooked `xpp_still_begin` entry on a synthetic 3120x64 packed Y0Y1CbCr
plane for OFF, WEAK, STRONG, thumbnail gating, and NULL malloc handling.
"""
from pathlib import Path
import sys

import numpy as np
import pytest

STILL_TESTS = Path(__file__).resolve().parents[3] / 'lib/xpp-still/xp4/tests'

from decomp.mods.lib.xpp_still.xp4.tests.xt3_still_effect_harness import (  # noqa: E402
                                        REGIONS,
                                        METADATA_BEGIN_COMPRESSION,
                                        load_linked_build,
                                        make_test_plane,
                                        plane_y,
                                        request_for,
                                        run_still_begin as run_request,
                                    )

REQUEST = request_for('clarity', 'color-chrome')
COUNTERS = ('color_chrome_shots', 'color_chrome_last_status', 'color_chrome_table_failed')


def run_still_begin(build, plane, *, blue, malloc_null=False):
    run = run_request(build, plane=plane, state={'clarity_value': 0, 'color_chrome_blue': blue},
                      counters=COUNTERS, malloc_null=malloc_null)
    run['plane_bytes'] = run['plane'].tobytes()
    run['meta_hits'] = [hit for hit in run['stub_hits'] if hit['address'] == METADATA_BEGIN_COMPRESSION]
    return run


pytestmark = pytest.mark.ninja_build(REQUEST)

CHROME_STATUS_APPLIED = 0
CHROME_STATUS_ALLOC_FAILED = 5


@pytest.fixture(scope='module')
def build():
    return load_linked_build(REQUEST)


def _mean_y(y_plane, region):
    x0, x1 = REGIONS[region]
    return float(y_plane[:, x0:x1].mean())


def test_fx_blue_off_leaves_plane_byte_identical(build):
    src = make_test_plane()
    run = run_still_begin(build, src, blue=0)
    assert run['counters']['xpp_still_begins'] == 1
    assert run['counters']['xpp_still_mains'] == 1
    assert run['counters']['xpp_still_ran'] == 0
    assert run['counters']['color_chrome_shots'] == 0
    assert run['plane_bytes'] == src.tobytes()


def test_fx_blue_weak_and_strong_darken_blue_cyan_magenta_keep_gray_and_chroma(build):
    src = make_test_plane()
    src_y = plane_y(src)

    weak = run_still_begin(build, src, blue=1)
    assert len(weak['meta_hits']) == 1
    assert weak['counters']['xpp_still_ran'] == 1
    assert weak['counters']['color_chrome_shots'] == 1
    assert weak['counters']['color_chrome_last_status'] == CHROME_STATUS_APPLIED
    weak_plane = np.frombuffer(weak['plane_bytes'], dtype=np.uint8).reshape(src.shape)
    assert np.array_equal(weak_plane[..., 2:], src[..., 2:])
    weak_y = plane_y(weak_plane)

    strong = run_still_begin(build, src, blue=2)
    assert len(strong['meta_hits']) == 1
    assert strong['counters']['xpp_still_ran'] == 1
    assert strong['counters']['color_chrome_shots'] == 1
    assert strong['counters']['color_chrome_last_status'] == CHROME_STATUS_APPLIED
    strong_plane = np.frombuffer(strong['plane_bytes'], dtype=np.uint8).reshape(src.shape)
    assert np.array_equal(strong_plane[..., 2:], src[..., 2:])
    strong_y = plane_y(strong_plane)

    # Neutral gray ramp is byte-identical.
    gx0, gx1 = REGIONS['gray_ramp']
    assert np.array_equal(weak_plane[:, gx0 // 2:gx1 // 2], src[:, gx0 // 2:gx1 // 2])
    assert np.array_equal(strong_plane[:, gx0 // 2:gx1 // 2], src[:, gx0 // 2:gx1 // 2])

    # Blue, cyan, and magenta darken with STRONG, and WEAK lies strictly between OFF and STRONG.
    for bar in ('blue', 'cyan', 'magenta'):
        off_mean = _mean_y(src_y, bar)
        weak_mean = _mean_y(weak_y, bar)
        strong_mean = _mean_y(strong_y, bar)
        assert strong_mean < weak_mean < off_mean, (bar, off_mean, weak_mean, strong_mean)


def test_fx_blue_skips_thumbnail_request(build):
    src = make_test_plane()[:, :80, :].copy()
    thumbnail = np.repeat(src[:60, :, :], 2, axis=0)
    thumb_bytes = thumbnail.tobytes()
    assert len(thumb_bytes) == 160 * 120 * 2
    run = run_still_begin(build, thumbnail, blue=2)
    assert run['counters']['xpp_still_begins'] == 1
    assert run['counters']['xpp_still_mains'] == 0
    assert run['counters']['xpp_still_ran'] == 0
    assert run['counters']['color_chrome_shots'] == 0
    assert run['plane_bytes'] == thumb_bytes


def test_fx_blue_malloc_null_leaves_plane_untouched(build):
    src = make_test_plane()
    run = run_still_begin(build, src, blue=2, malloc_null=True)
    assert run['counters']['xpp_still_begins'] == 1
    assert run['counters']['xpp_still_mains'] == 1
    assert run['counters']['color_chrome_shots'] == 1
    assert run['counters']['color_chrome_table_failed'] == 1
    assert run['counters']['color_chrome_last_status'] == CHROME_STATUS_ALLOC_FAILED
    assert run['plane_bytes'] == src.tobytes()
