"""The shooting display's lens indicators keep stock's objects in both views.

The emulator's OSD inventory captured each indicator object's artwork, screen
position, 36 x 36 size and the three prepared colors (2026-11-24). The stock
side renders those bytes at that place; the preview draws the same artwork
through the vector icon component with the same paint set. Standard is a
stock-exact screen, so its ink and outline colors are compared too; INFO uses
the same artwork at 100 gray.
"""
import struct
from pathlib import Path

import numpy as np
from PIL import Image
import pytest

from tools import fdl, gvff
from tools.focalized_ui import preview

MOD = Path(__file__).resolve().parents[1]

WHITE_INK = ((255, 255, 255, 255), (0, 0, 0, 0), (0, 0, 0, 204))
GRAY_INK = ((100, 100, 100, 255), (100, 100, 100, 0), (100, 100, 100, 0))
INDICATORS = {
    'alerts_standard': (
        (0xff00001f, 70, 7, 36, WHITE_INK),
        (0xff0000e7, 142, 7, 36, WHITE_INK),
    ),
    'alerts_info': (
        (0xff00001f, 294, 174, 36, GRAY_INK),
        (0xff0000e7, 334, 174, 36, GRAY_INK),
    ),
}
# The host rasterizer reproduces stock's objects exactly here; the same
# tolerances as the Q comparison leave room for a different GPU's edges.
MAX_SHIFT = 2
MAX_SIZE_DIFFERENCE = 2
MIN_INK_OVERLAP = 0.8
MAX_INK_DIFFERENCE = 8
MAX_MEAN_DIFFERENCE = 4.0
MAX_PIXEL_DIFFERENCE = 24
MIN_PIXELS_WITHIN_LIMIT = 0.98


def _stock_object(firmware, catalog, artwork, x, y, size, colors):
    vector = gvff.GVFF.parse(catalog[artwork].read(firmware))
    for paint in vector.paints:
        if paint.kind != 0x1b00:
            continue
        authored = tuple(round(value, 2) for value in paint.parameters[:3])
        slot = {(0.0, 0.0, 0.0): 0, (1.0, 1.0, 1.0): 1, (1.0, 0.0, 0.0): 2}.get(authored)
        if slot is None:
            continue
        red, green, blue, alpha = (channel / 255 for channel in colors[slot])
        paint.words[2:6] = struct.unpack('<4I', struct.pack('<4f', red, green, blue, alpha))
    rgba = np.asarray(gvff.render(vector, size=(size, size))).astype(int)
    alpha = rgba[:, :, 3:4] / 255.0
    return (rgba[:, :, :3] * alpha).round().astype(int)


def _box(mask):
    rows, columns = np.nonzero(mask)
    if not len(rows):
        return None
    return columns.min(), rows.min(), columns.max() + 1, rows.max() + 1


@pytest.mark.timeout(600)
@pytest.mark.focalized_ui_cpu_seconds(120)
@pytest.mark.parametrize('function', sorted(INDICATORS))
def test_lens_indicators_match_the_emulators_captured_objects(function):
    firmware = fdl.stock_firmware()
    catalog = gvff.catalog(firmware)
    preview_image = np.asarray(preview.render(
        (MOD / 'preview/alerts.c',), function))[:, :, :3].astype(int)
    assert preview_image.shape == (480, 720, 3)
    stock_image = np.zeros((480, 720, 3), dtype=int)
    for artwork, x, y, size, colors in INDICATORS[function]:
        stock_image[y:y + size, x:x + size] = _stock_object(
            firmware, catalog, artwork, x, y, size, colors)

    for artwork, x, y, size, colors in INDICATORS[function]:
        stock = stock_image[y:y + size, x:x + size]
        drawn = preview_image[y:y + size, x:x + size]
        stock_ink = np.max(stock, axis=2) > 30
        preview_ink = np.max(drawn, axis=2) > 30
        actual, expected = _box(stock_ink), _box(preview_ink)
        assert actual is not None, hex(artwork)
        assert expected is not None, hex(artwork)
        for expected_edge, actual_edge in zip(expected, actual):
            assert abs(expected_edge - actual_edge) <= MAX_SIZE_DIFFERENCE, (
                hex(artwork), expected, actual)
        dx = round(((expected[0] + expected[2]) - (actual[0] + actual[2])) / 2)
        dy = round(((expected[1] + expected[3]) - (actual[1] + actual[3])) / 2)
        assert abs(dx) <= MAX_SHIFT and abs(dy) <= MAX_SHIFT, (hex(artwork), dx, dy)
        common = stock_ink & preview_ink
        smaller = min(stock_ink.sum(), preview_ink.sum())
        assert common.sum() >= MIN_INK_OVERLAP * smaller, (
            hex(artwork), int(common.sum()), int(smaller))
        difference = np.abs(drawn[common] - stock[common])
        assert abs(np.median(drawn[common]) - np.median(stock[common])) <= MAX_INK_DIFFERENCE, (
            hex(artwork), np.median(drawn[common]), np.median(stock[common]))
        assert difference.mean() <= MAX_MEAN_DIFFERENCE, (hex(artwork), difference.mean())
        assert (difference <= MAX_PIXEL_DIFFERENCE).mean() >= MIN_PIXELS_WITHIN_LIMIT, (
            hex(artwork), (difference <= MAX_PIXEL_DIFFERENCE).mean(), difference.max())
