"""X-S10 3.11: SMOOTH SKIN EFFECT in the photograph.

The sensor sees skin tones with fine texture and dark strands. The camera starts with STRONG saved: one photograph with
STRONG, one with WEAK and one with OFF. lib/smooth-skin, built for the host, smooths the OFF photograph at each level.
Each photograph must equal its own level's picture within the JPEG's error, and be far from OFF and the other level.

The pictures are compared as means of 4 x 4 pixels, the blocks the pass measures texture in, because the effect is
smaller than the JPEG's error in a single pixel. A photograph differs from the developed picture it was made from by
0.065 levels there (0.26 in single pixels), so two photographs of one picture differ by about 0.09."""
from io import BytesIO

import numpy as np
from PIL import Image

from decomp.mods.lib.smooth_skin.tests import smooth_skin_host
from emulator.viewer.xs10_311 import focal_nav as nav
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.still_photos import Photographs, packed, planes, saved, unpacked

WIDTH, HEIGHT = 6240, 4160
ROW = 'SMOOTH SKIN EFFECT'
LEVELS = {'STRONG': 2, 'WEAK': 1}      # X70_SMOOTH_SKIN_*
JPEG_ERROR = 0.1                       # levels, of 4 x 4 means
SHOWN = 0.3                            # WEAK, the smaller effect, changes this picture by 0.37
LONGEST_STRETCH_MS = 60                # XPP_STILL_SLICE_MS (50) and one step of the kernel's 10 ms clock
SKIN = ((244, 208, 177), (224, 172, 138), (198, 134, 98), (160, 100, 70), (110, 68, 48), (70, 44, 34))
STRAND = (38, 28, 24)


def _scene():
    """A BMP: six skin tones, one a column, in four rows of texture (the last has none); a grey ramp below."""
    rng = np.random.default_rng(144)

    def texture(cell, deviation, rows):
        noise = Image.fromarray(rng.normal(0, 1, (rows // cell + 2, WIDTH // cell + 2)).astype(np.float32))
        noise = np.asarray(noise.resize((WIDTH, rows), Image.Resampling.BICUBIC))
        return (deviation * noise / noise.std())[..., None]

    band = HEIGHT // 5
    picture = np.empty((HEIGHT, WIDTH, 3), np.float32)
    picture[:] = np.array(SKIN, np.float32)[np.arange(WIDTH) * len(SKIN) // WIDTH]
    for row, layers in enumerate((((5, 6),), ((8, 8),), ((5, 5), (14, 8)))):
        for cell, deviation in layers:
            picture[row * band:(row + 1) * band] += texture(cell, deviation, band)
    for x in range(400, WIDTH, 1040):
        for k in range(6):
            picture[:4 * band, x + 40 * k:x + 40 * k + 3 + k] = STRAND
    picture[4 * band:] = np.linspace(16, 235, WIDTH, dtype=np.float32)[:, None]
    picture[4 * band:] += texture(8, 6, HEIGHT - 4 * band)
    out = BytesIO()
    Image.fromarray(np.clip(picture + 0.5, 0, 255).astype(np.uint8)).save(out, 'BMP')
    return out.getvalue()


def _distance(one, other):
    """The mean difference of two photographs' brightness, in means of 4 x 4 pixels."""
    one, other = (ycc[..., 0].astype(np.float32).reshape(HEIGHT // 4, 4, WIDTH // 4, 4).mean((1, 3)) for ycc in (one, other))
    return round(float(np.abs(one - other).mean()), 3)


def _smoothed(library, photograph, level):
    status, plane = smooth_skin_host.apply(library, packed(photograph), level)
    assert status == 0, (level, status)
    return unpacked(plane)


@still_capture_inputs
@card_files(saved({'smooth-skin': {'level': 'strong'}}))
@walkthrough('Smooth the skin in a photograph on the X-S10', role='test')
def skin_in_photograph(camera, guide):
    camera.board.native.set_scene_picture(bmp=_scene())
    guide.report['fixtures'].append(dict(
        description='Skin tones with fine texture as the sensor picture', limits='A drawn picture, not a person.'))
    photographs = Photographs(camera, guide, nav)
    photographs.start('smooth')
    on = {}
    for name in LEVELS:
        if on:
            photographs.choose(((), ROW, name))
        on[name] = planes(photographs.take(f'{ROW} {name}', 'smooth'))
        shot = guide.report['still_chain'][-1]
        assert nav.mod_int(camera, 'smooth_skin_last_status') == 0
        assert shot['stretch_ms'] <= LONGEST_STRETCH_MS, ('the pass keeps its task for too long', shot)
    photographs.choose(((), ROW, 'OFF'))
    off = planes(photographs.take(f'{ROW} OFF'))

    library = smooth_skin_host.build(WIDTH)
    drawn = {name: _smoothed(library, off, level) for name, level in LEVELS.items()}
    for name, other in (('STRONG', 'WEAK'), ('WEAK', 'STRONG')):
        with guide.step(f'The photograph is smoothed at {name}'):
            report = dict(level=name, over_off=_distance(on[name], off), over_level=_distance(on[name], drawn[name]),
                          over_other_level=_distance(on[name], drawn[other]))
            guide.report.setdefault('smooth_skin', []).append(report)
            print('SMOOTH SKIN PHOTOGRAPH', report, flush=True)
            assert report['over_level'] < JPEG_ERROR, ('the photograph is not what the effect draws', report)
            assert min(report['over_off'], report['over_other_level']) > SHOWN, ('the photograph shows another level', report)
