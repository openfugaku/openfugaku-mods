"""Positive -> camera negative JPEG -> standard inversion, against the camera's
normal positive JPEG. Shared by the tests and the review sheets."""
from dataclasses import dataclass
import io
from pathlib import Path
import sys

import numpy as np
from PIL import Image

from decomp.mods.lib.film_negative import model  # noqa: E402

QUALITY = 95            # about the camera's FINE; 4:2:2 like its encoder


def jpeg(rgb8, quality=QUALITY):
    out = io.BytesIO()
    Image.fromarray(rgb8).save(out, 'JPEG', quality=quality, subsampling=1)
    return out.getvalue()


def decode_jpeg(data):
    return np.asarray(Image.open(io.BytesIO(data)).convert('RGB'))


@dataclass
class Result:
    positive: np.ndarray      # the camera's normal positive JPEG, decoded (h, w, 3) uint8
    negative: np.ndarray      # the negative JPEG, decoded
    inverted: np.ndarray      # its standard inversion, uint8
    delta_e: np.ndarray       # CIEDE2000 per pixel, positive against inverted

    @property
    def mean(self):
        return float(self.delta_e.mean())

    @property
    def p95(self):
        return float(np.percentile(self.delta_e, 95))

    def curves(self, bins=16):
        return model.tone_curves(self.positive, self.inverted, bins)


def run(rgb8, negate=model.negate_packed, quality=QUALITY, **invert):
    """`rgb8` is the developed picture; the camera packs it 4:2:2, the mod
    negates the packed plane with `negate`, and both planes are encoded."""
    packed = model.pack(rgb8)
    positive = decode_jpeg(jpeg(model.unpack(packed), quality))
    negative = decode_jpeg(jpeg(model.unpack(negate(packed)), quality))
    inverted = np.clip(np.rint(model.invert(negative, **invert)*255), 0, 255).astype(np.uint8)
    delta_e = model.delta_e_2000(model.lab(positive/255.), model.lab(inverted/255.))
    return Result(positive, negative, inverted, delta_e)
