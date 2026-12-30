"""CLARITY keeps its size in the saved JPEG at 35 and 50 mm. With DIGITAL TELE-CONV. upscaling on, the encoder
scales a centered window of the plane up by 1.25 or 1.79 after the pass, so the blur behind the local contrast is narrowed by the same zoom;
with it off (the default) the window is saved at its own size and the blur keeps 28 mm's size in pixels
(lib/clarity x70_clarity_picture_zoom). Clarity's change is the +5 photograph minus the 0 one at the same focal length
and manual exposure; its spread is the mean distance from a vertical luma step of clarity's two lobes (the
overshoot on the light side, the undershoot on the dark side, within 600 pixels of where the step is; JPEG re-encoding leaves a few
hundredths of a code elsewhere, so changes under a quarter code are left out), measured on the saved JPEG."""
import json

import numpy as np

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.exposure import manual_exposure
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from tools.walkthroughs.teleconverter import FOCAL_LENGTHS, effect_pairs, offered

TOLERANCE = 0.10


def spread(on, off):
    h, w = on.shape
    change = (on-off)[h//2-400:h//2+400].mean(axis=0)
    # The step where the OFF picture crosses halfway: the teleconverter's window is not exactly centered
    # (the 50 mm JPEG has the step 16 pixels right of the middle).
    profile = off[h//2-400:h//2+400].mean(axis=0)
    edge = int(np.argmax(profile >= (profile[:w//4].mean()+profile[-w//4:].mean())/2))
    d = np.arange(1, 600)
    lobes = np.maximum(change[edge-1+d], 0)+np.maximum(-change[edge-d], 0)   # overshoot right, undershoot left
    lobes[lobes < 0.25] = 0
    return float((lobes*d).sum()/lobes.sum()), float(lobes.sum())


def _guide(other, upscale=True):
    focal = FOCAL_LENGTHS[other]

    def run(camera, guide):
        manual_exposure(camera, guide, iso=200)
        manual_focus(camera, guide)
        rgb = np.full((3264, 4896, 3), 70, np.uint8)
        rgb[:, 2448:] = 150
        with guide.fixture('A vertical step from dark to light gray'):
            camera.set_scene_rgb(4896, 3264, rgb.tobytes())
        pairs = effect_pairs(camera, guide, other, 'CLARITY',
                             lambda: apply_menu_choice(camera, guide, 'clarity_item', 5, '0'),
                             lambda: apply_menu_choice(camera, guide, 'clarity_item', 0, '+5'))
        found = {f: dict(zip(('spread', 'change'), (round(v, 2) for v in spread(on, off))))
                 for f, (on, off) in pairs.items()}
        found['zoom'] = camera.word(camera.symbols['clarity_last_zoom'])
        guide.report['clarity'] = found
        assert found['zoom'] == ((3279, 2295)[other-1] if upscale else 4096), found
        ratio = found[focal]['spread']/found['28mm']['spread']
        assert abs(ratio-1) <= TOLERANCE, (focal, round(ratio, 3), found)
    run.__name__ = f'local_contrast_size{"" if upscale else "_native"}_{focal}'
    settings = json.dumps({'clarity': {'value': 5}, 'teleconverter': {'upscale_jpeg': upscale}}).encode() + b'\n'
    saved = '' if upscale else ', the crop saved at its own size,'
    return card_files({'FUJIMOD/SETTINGS.JSN': settings})(
        walkthrough(f'Keep CLARITY the same size at {focal}{saved} as at 28mm')(run))


if offered():
    local_contrast_size_35mm = _guide(1)
    local_contrast_size_50mm = _guide(2)
    local_contrast_size_native_35mm = _guide(1, upscale=False)
    local_contrast_size_native_50mm = _guide(2, upscale=False)
