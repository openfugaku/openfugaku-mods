"""Synthetic positives for the round-trip tests: a ColorChecker, a gray ramp,
a hue and brightness sweep, a sky and a skin gradient, with a little sensor
noise (seeded), as RGB uint8."""
import colorsys

import numpy as np

# ColorChecker 24 in sRGB (BabelColor average), row by row.
COLORCHECKER = (
    (115, 82, 68), (194, 150, 130), (98, 122, 157), (87, 108, 67), (133, 128, 177), (103, 189, 170),
    (214, 126, 44), (80, 91, 166), (193, 90, 99), (94, 60, 108), (157, 188, 64), (224, 163, 46),
    (56, 61, 150), (70, 148, 73), (175, 54, 60), (231, 199, 31), (187, 86, 149), (8, 133, 161),
    (243, 243, 242), (200, 200, 200), (160, 160, 160), (122, 122, 121), (85, 85, 85), (52, 52, 52),
)


def chart(width=1536, height=1024, noise=1.5, seed=11):
    rng = np.random.default_rng(seed)
    img = np.zeros((height, width, 3), np.float64)
    band = height//8
    # Rows 0-3 bands: the ColorChecker, 6 x 4 patches.
    pw, ph = width//6, band
    for i, color in enumerate(COLORCHECKER):
        x, y = (i % 6)*pw, (i//6)*ph
        img[y:y+ph, x:x+pw] = color
    # Band 4: a gray ramp 0..255 with black and white ends.
    y = 4*band
    img[y:y+band] = np.linspace(0, 255, width)[None, :, None]
    # Band 5: hues across, brightness down.
    y = 5*band
    hues = np.linspace(0, 1, width, endpoint=False)
    values = np.linspace(1.0, 0.25, band)
    sweep = np.array([[colorsys.hsv_to_rgb(h, 0.75, v) for h in hues[::8]] for v in values])*255
    img[y:y+band] = np.repeat(sweep, 8, axis=1)[:, :width]
    # Band 6: a sky gradient; band 7: a skin gradient into shadow.
    y = 6*band
    t = np.linspace(0, 1, band)[:, None, None]
    img[y:y+band] = (1-t)*np.array([70, 120, 200])+t*np.array([200, 225, 245])
    y = 7*band
    s = np.linspace(0, 1, width)[None, :, None]
    img[y:y+band] = s*np.array([230, 180, 155])+(1-s)*np.array([40, 25, 20])
    img += rng.normal(0, noise, img.shape)
    return np.clip(np.rint(img), 0, 255).astype(np.uint8)
