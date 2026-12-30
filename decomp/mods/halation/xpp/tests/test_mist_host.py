"""MIST FILTER at the X100F's geometries: lib/mist (the X70's sources, unchanged) compiled for the host against the
prototype (lib/mist/tests/reference_mist.py, params.json) with the X100F adapter's cells and sigma scale
(lib/still-passes/xpp/diffusion: the light pass's cells, sigmas x 0.8 relative to the 3:2 frame's width), next to the X70 engine
at the X70's own geometry (4896 wide, 16-pixel cells, sigmas x 1) on the same content.

Reuses lib/mist/tests/test_host.py (packed 4:2:2 raster, the reference through the same 4:2:2 round trip). The
pictures (the prototype's synthetic scene and its real inputs, MIST_PROTO_INPUTS) are resized to each window. Every
render prints one JSON line (mean / p99.9 / max luma difference against the prototype, and the effect's size).

Criterion (asserted on the photographs at L, M and S): the port is no further from the prototype than the X70 is at
its own geometry: mean and p99.9 within lib/mist's limits (3; 9) or within 0.3 / 4 luma levels of the X70 render of the same picture
and look (24-pixel cells are coarser than the X70's 16 on 4896, so a lamp's first glow ring differs a little more). Printed only (KNOWN below): the synthetic scene and 1:1 S. lib/mist's gate rejects a bright component whose
area exceeds .005 of the cell plane's width squared; the synthetic scene's clipped ramp end sits at that threshold
(X70 4896/16: .00516, rejected by a hair; X100F 6000/24 accepted), so the X100F gives it a strong glow the X70 and the
prototype do not: a model threshold flip with the cell size, not an arithmetic difference (the window equals the X70
engine at the same cells byte for byte: the cardkit plugin). 1:1 S (12-pixel cells) flips a component on real-2.
"""
import json
import os
from pathlib import Path
import unittest

import numpy as np
import pytest
from PIL import Image

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.mist.tests import test_host as base            # noqa: E402

LENS_SCALE = 205                    # lib/still-passes/xpp/diffusion: sigmas x 0.8 (Q8)
# lib/still-passes/xpp/light.c's geometry (FM_XppStillCells) for the X100F windows: (name, width, height, cell)
WINDOWS = [('L', 6000, 4000, 24), ('M', 4240, 2832, 20), ('S', 3008, 2000, 16), ('1:1 S', 2000, 2000, 12)]
X70 = ('X70', 4896, 3264, 16)
LOOKS = [(0, 1), (2, 3)]            # BLACK 1/4, WARM 1 (every type x grade: L on the first two pictures)


def adapter_scale(width, height):
    span = min(max(width, height * 3 // 2), 6000)
    return min(512, max(64, (LENS_SCALE * span + width // 2) // width))


class MistX100F(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.engine = base.MistEngine()
        cls.ref = base.reference()
        cls.params = json.loads((base.LIB / 'params.json').read_text())

    def compare(self, rgb, t, g, cell, scale):
        kind = base.TYPES[t]
        c = self.engine.config(t, g + 1)
        c.reduction, c.scale = cell, scale
        ours = base.to_rgb(self.engine.run(c, base.to_packed(rgb)))
        row = dict(self.ref.row_for(self.params, kind, base.GRADES[g]))
        row['sigmas'] = [s * scale / 256 for s in row['sigmas']]
        img = self.ref.linear(rgb.astype(np.float32) / 255)
        theirs = np.uint8(np.clip(self.ref.srgb(self.ref.render(img, row, self.params)), 0, 1) * 255 + 0.5)
        theirs = base.to_rgb(base.to_packed(theirs))
        d = np.abs(base.luma(ours) - base.luma(theirs))
        return dict(mean=round(float(d.mean()), 3), p999=round(float(np.percentile(d, 99.9)), 2),
                    max=round(float(d.max()), 1),
                    effect=round(float(np.abs(base.luma(theirs) - base.luma(base.to_rgb(base.to_packed(rgb)))).mean()), 2))

    # Every reference picture through every window and grade: far over the 60 s budget
    # (MIST_PICTURES limits it for a quick run), so it runs with the slow tests.
    @pytest.mark.timeout(3600)
    def test_x100f_windows_against_the_x70(self):
        pictures = base.pictures()
        if os.environ.get('MIST_PICTURES'):
            pictures = pictures[:int(os.environ['MIST_PICTURES'])]
        for p, (name, path) in enumerate(pictures):
            with Image.open(path) as im:
                src = im.convert('RGB')
            def window(w, h):
                # the picture cropped to the window's aspect, then resized to it
                sw, sh = src.size
                if sw * h > sh * w:
                    cw = sh * w // h; box = ((sw - cw) // 2, 0, (sw - cw) // 2 + cw, sh)
                else:
                    ch = sw * h // w; box = (0, (sh - ch) // 2, sw, (sh - ch) // 2 + ch)
                return np.asarray(src.crop(box).resize((w, h), Image.Resampling.BICUBIC))
            synthetic = name == 'synthetic'
            x70_rgb = window(X70[1], X70[2])
            looks = [(t, g) for t in range(3) for g in range(4)] if p < 2 else LOOKS
            x70 = {lk: self.compare(x70_rgb, *lk, X70[3], 256) for lk in looks}
            for wname, w, h, cell in WINDOWS:
                rgb = window(w, h)
                for t, g in (looks if wname == 'L' else LOOKS):
                    r = self.compare(rgb, t, g, cell, adapter_scale(w, h))
                    x = x70.get((t, g)) or self.compare(x70_rgb, t, g, X70[3], 256)
                    out = dict(picture=name, window=wname, cell=cell, scale=adapter_scale(w, h), type=base.TYPES[t],
                               grade=base.GRADES[g], **r, x70_mean=x['mean'], x70_p999=x['p999'])
                    print(json.dumps(out), flush=True)
                    limit = base.SYNTHETIC_MAX_LIMIT if synthetic else base.MAX_LIMIT
                    if synthetic or wname == '1:1 S':
                        continue                                    # KNOWN (docstring): printed only
                    with self.subTest(**{k: out[k] for k in ('picture', 'window', 'type', 'grade')}):
                        self.assertTrue(r['mean'] < base.MEAN_LIMIT or r['mean'] <= x['mean'] + 0.3, out)
                        self.assertTrue(r['p999'] < limit or r['p999'] <= x['p999'] + 4, out)


if __name__ == '__main__':
    unittest.main()
