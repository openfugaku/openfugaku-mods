"""A textured patch on a gray ramp, and its fine texture measured on a saved JPEG."""
from hashlib import sha256
from io import BytesIO
from pathlib import Path
import sys

import numpy as np
from PIL import Image

from decomp.mods.lib.smooth_skin.tests import smooth_skin_model as model  # noqa: E402
from tools.walkthroughs.films.catalog import fresh_photo_dimensions

FIELD = 128                        # the patch mean
RAMP = 64, 192                     # the field, left to right: live view needs coarse detail
SIDE = 1200                        # the patch, centered
INSET = 100                        # measured inside its edges
CELL = 3                           # texture cells, px: survive demosaic and NR
AMPLITUDE = 6                      # faint texture: the pass damps it, edges it keeps


def geometry(camera):
    """The body's full-size photograph and the patch's corner in it: one scene pixel per photo pixel."""
    width, height = fresh_photo_dimensions(camera.catalog.firmware_id)
    return width, height, (width - SIDE) // 2, (height - SIDE) // 2


def draw(camera, guide):
    width, height, x, y = geometry(camera)
    rng = np.random.default_rng(7)
    ramp = np.linspace(*RAMP, width).astype(np.uint8)
    rgb = np.repeat(np.broadcast_to(ramp, (height, width))[:, :, None], 3, axis=2).copy()
    cells = rng.integers(-AMPLITUDE, AMPLITUDE + 1, (SIDE // CELL, SIDE // CELL))
    texture = np.kron(cells, np.ones((CELL, CELL), int))
    rgb[y:y + SIDE, x:x + SIDE] = np.clip(FIELD + texture, 0, 255)[:, :, None]
    data = rgb.tobytes()
    with guide.fixture('A textured gray patch on a gray ramp'):
        camera.set_scene_rgb(width, height, data)
    guide.report['texture_scene'] = dict(width=width, height=height, cell=CELL, sha256=sha256(data).hexdigest())


def luma(camera, path):
    """The patch's stored Y."""
    width, height, left, top = geometry(camera)
    with Image.open(BytesIO(camera.card_file(path))) as image:
        assert image.size == (width, height), image.size
        y = np.asarray(image.convert('YCbCr'))[:, :, 0]
    return y[top + INSET:top + SIDE - INSET, left + INSET:left + SIDE - INSET]


def texture(y):
    """Variance of the luma minus its radius-1 box mean: the finest band."""
    return float(np.var(y.astype(float) - model.box_q4(y, 1) / 16))


def predicted(off_y, level):
    """The pass's texture ratio to OFF, applied to the OFF photograph's luma."""
    return texture(model.apply_luma(off_y, level)) / texture(off_y)
