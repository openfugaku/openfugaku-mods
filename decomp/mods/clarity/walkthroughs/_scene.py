"""The CLARITY walkthrough scene and measurements.

A checkerboard of 256-pixel squares, 70 and 150 sRGB, covers the 4896 x 3264
scene: broad midtone structure whose local mean differs from each square
(the clarity mask is large and of opposite sign in dark and light squares),
away from the protected highlights and shadows. The scene is external sensor
input; nothing here patches a plane or a saved file."""
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import sys

import numpy as np
from PIL import Image

from decomp.mods.lib.clarity.tests import clarity_oracle as oracle  # noqa: E402
from decomp.mods.lib.clarity.tests import clarity_scenes as scenes  # noqa: E402

WIDTH, HEIGHT = 4896, 3264
SQUARE = 256
DARK, LIGHT = 70, 150
# Squares measured, inside the frame of every aspect ratio (65:24 keeps rows
# 728..2536 and every aspect keeps columns 816..4079).
COLUMNS, ROWS = range(4, 15), range(3, 9)
CENTER = 0.4                      # fraction of each square, centered, that is measured


def draw(camera, guide):
    yy, xx = np.ogrid[0:HEIGHT, 0:WIDTH]
    light = ((xx // SQUARE + yy // SQUARE) % 2 == 0)
    rgb = np.where(light[..., None], np.uint8(LIGHT), np.uint8(DARK)).repeat(3, axis=2)
    data = rgb.tobytes()
    with guide.fixture('A checkerboard of 70 and 150 gray squares, 256 pixels each'):
        camera.set_scene_rgb(WIDTH, HEIGHT, data)
    guide.report['checkerboard'] = dict(width=WIDTH, height=HEIGHT, square=SQUARE, dark=DARK, light=LIGHT,
                                        sha256=sha256(data).hexdigest())


def luma(camera, photo, size):
    path = photo['path']
    store = camera.photo_store
    payload = store.get(path).payload if path in store else camera.card_file(path)
    with Image.open(BytesIO(payload)) as image:
        assert image.size == size, (image.size, size)
        return np.asarray(image.convert('YCbCr').getchannel('Y'))


def contrast(y, size, full=(WIDTH, HEIGHT)):
    """Mean light square minus mean dark square, at the squares' centers, in a
    frame that is the centered crop `full` of the scene scaled to `size`."""
    left, top = (WIDTH - full[0]) / 2, (HEIGHT - full[1]) / 2
    scale = size[0] / full[0]
    means = {True: [], False: []}
    for j in ROWS:
        for i in COLUMNS:
            inset = SQUARE * (1 - CENTER) / 2
            x0, y0 = (i * SQUARE + inset - left) * scale, (j * SQUARE + inset - top) * scale
            x1, y1 = (i * SQUARE + SQUARE - inset - left) * scale, (j * SQUARE + SQUARE - inset - top) * scale
            means[(i + j) % 2 == 0].append(y[int(y0):int(y1), int(x0):int(x1)].mean())
    return float(np.mean(means[True]) - np.mean(means[False]))


def predicted(y_off, value, size, full=(WIDTH, HEIGHT)):
    """The reference implementation applied to the OFF shot's luma."""
    if size != full:
        # The body filters the full plane and makes the smaller JPEG from its
        # result, so the reference runs at `full` too; a smaller OFF frame is
        # carried up to it because the scene's structure is flat squares.
        from PIL import Image
        up = np.asarray(Image.fromarray(y_off.astype(np.uint8)).resize(full, Image.Resampling.LANCZOS))
        packed = scenes.pack(up)
        out = oracle.apply(packed, value)[0][:, :, :2].reshape(up.shape)
        down = np.asarray(Image.fromarray(np.clip(out, 0, 255).astype(np.uint8)).resize(
            size, Image.Resampling.LANCZOS))
        return contrast(down, size, full)
    packed = scenes.pack(y_off)
    out = oracle.apply(packed, value)[0]
    return contrast(out[:, :, :2].reshape(y_off.shape), size, full)
