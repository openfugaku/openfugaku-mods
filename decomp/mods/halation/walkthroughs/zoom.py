"""HALATION keeps its size in the saved JPEG at 35 and 50 mm. With DIGITAL TELE-CONV. upscaling on, the encoder
scales a centered window of the plane up by 1.25 or 1.79 after the glow, so the glow's spread is scaled down by the same zoom
(cells of 16 pixels times the zoom and lib/halation config.scale, x70_halo_zoom_scale). The glow is the ON photograph minus the OFF one at the same focal length and manual
exposure; its spread is the glow's mean distance beyond the clipped lamp's edge, weighted by the light it adds,
measured on the saved JPEG. The lamp is shrunk by the teleconverter's crop, so every focal length saves the same
picture: a bigger source glows wider, and the glow must not change with the lens. With upscaling off (the default)
the crop is saved at its own size, so the glow is 28 mm's, pixel for pixel: the lamp keeps its size and the still
passes report no enlargement (halation scale 256)."""
import json

import numpy as np

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.exposure import manual_exposure
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.teleconverter import CROP, FOCAL_LENGTHS, effect_pairs, offered

TOLERANCE = 0.10
LAMP = 24                       # scene pixels
STRONG = 3


def spread(on, off):
    h, w = off.shape
    lit = off >= 250
    assert lit.sum() > 100, ('the lamp clips', int(lit.sum()))
    yy, xx = np.nonzero(lit)
    edge = float(np.sqrt(lit.sum()/np.pi))
    rr = np.hypot(*np.mgrid[:h, :w]-np.array([yy.mean(), xx.mean()])[:, None, None])
    ring = (rr > edge+3) & (rr < edge+900)
    glow = np.maximum(on[ring]-off[ring], 0)
    return float((glow*(rr[ring]-edge)).sum()/glow.sum()), float(glow.sum()), edge


def _guide(other, upscale=True):
    focal = FOCAL_LENGTHS[other]

    def run(camera, guide):
        manual_exposure(camera, guide, iso=3200)
        manual_focus(camera, guide)
        distance = np.hypot(*np.mgrid[0:3264, 0:4896]-np.array([1632, 2448])[:, None, None])

        def lamp(index):
            rgb = np.full((3264, 4896, 3), 10, np.uint8)
            rgb[distance <= LAMP*(CROP[FOCAL_LENGTHS[index]] if upscale else 1)] = 255
            return rgb
        want = STRONG | 1 << 16
        pairs = effect_pairs(camera, guide, other, 'HALATION',
                             lambda: apply_menu_choice(camera, guide, 'halation_strength_item', 0, 'OFF'),
                             lambda: apply_menu_choice(camera, guide, 'halation_strength_item', STRONG, 'STRONG'),
                             ready=lambda: camera.word(camera.symbols['halation_building']) == 0 and
                             (camera.word(camera.symbols['halation_strength']) == 0 or
                              camera.word(camera.symbols['halation_ready']) == want),
                             scene=lamp)
        found = {f: dict(zip(('spread', 'light', 'edge'), (round(v, 2) for v in spread(on, off))))
                 for f, (on, off) in pairs.items()}
        found['scale'] = camera.word(camera.symbols['halation_scale'])
        found['cell'] = camera.word(camera.symbols['halation_cell'])
        guide.report['glow'] = found
        assert (found['cell'], found['scale']) == (((16, 167), (12, 142))[other-1] if upscale else (16, 256)), found
        ratio = found[focal]['spread']/found['28mm']['spread']
        assert abs(ratio-1) <= TOLERANCE, (focal, round(ratio, 3), found)
    run.__name__ = f'glow_size{"" if upscale else "_native"}_{focal}'
    settings = json.dumps({'halation': {'strength': 'strong', 'color': 'warm'},
                           'teleconverter': {'upscale_jpeg': upscale}}).encode() + b'\n'
    saved = '' if upscale else ', the crop saved at its own size,'
    return card_files({'FUJIMOD/SETTINGS.JSN': settings})(
        walkthrough(f'Keep the halation glow the same size at {focal}{saved} as at 28mm')(run))


if offered():
    glow_size_35mm = _guide(1)
    glow_size_50mm = _guide(2)
    glow_size_native_35mm = _guide(1, upscale=False)
    glow_size_native_50mm = _guide(2, upscale=False)
