"""The embedded-previews guide finds the crop, not the edge of the lit scene."""
import importlib

import numpy as np
from PIL import Image

guide = importlib.import_module('decomp.mods.aspect-ratio.walkthroughs.embedded_previews')


def preview(top, bottom, dark_from, lit_share):
    """A 320x240 preview lit from `top` to `bottom`, whose rows from
    `dark_from` are lit over only `lit_share` of their width."""
    pixels = np.zeros((240, 320, 3), np.uint8)
    pixels[top:bottom] = 190
    pixels[dark_from:bottom, int(320 * lit_share):] = 20
    return Image.fromarray(pixels)


def test_a_dark_foreground_is_part_of_the_picture():
    assert guide.lit_box(preview(62, 174, 136, .35)) == (0, 62, 320, 112)


def test_an_uncropped_preview_is_not_taken_for_a_crop():
    box = guide.lit_box(preview(14, 226, 136, .35))
    assert box == (0, 14, 320, 212)
    assert guide.shape_error(box, (4896, 1728)) > guide.TOLERANCE['preview']


def test_pixels_past_the_edge_do_not_move_it():
    image = preview(62, 174, 174, 1)
    for x in range(0, 320, 16):
        image.putpixel((x, 175), (60, 60, 60))
    assert guide.lit_box(image) == (0, 62, 320, 112)
