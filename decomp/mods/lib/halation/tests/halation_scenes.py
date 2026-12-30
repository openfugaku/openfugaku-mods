"""Halation test scenes and measurements (synthetic; no camera data).

The selectivity card is a 4896 x 3264 dark field with point lights of four
sizes, a lit window with mullions and fine dark lines, a large white wall at
the same clip level in a lit room (a bright band between it and the dark
field), and a bright unclipped white patch.
"""
import numpy as np
from PIL import Image

WIDTH, HEIGHT = 4896, 3264
LIGHTS = ((500, 500, 3), (1100, 500, 8), (1700, 500, 20), (2400, 600, 45))   # x, y, radius
WINDOW = (500, 1700, 1300, 2300)          # x0, y0, x1, y1
MULLION = 6                               # half-width of the window's cross
WALL_X = 3400                             # wall from here to the right edge
ROOM = (3000, 190)                        # lit room from here to the wall, Y
WHITE = (1900, 2600, 2600, 3100)          # unclipped Y 236 patch
DARK = (100, 3000, 1500, 3200)            # far from every source
BAND = (4, 150)                           # px outside a source edge


def card():
    rng = np.random.default_rng(1)
    y = np.clip(rng.normal(22, 2, (HEIGHT, WIDTH)), 0, 255)
    yy, xx = np.mgrid[0:HEIGHT, 0:WIDTH]
    for cx, cy, r in LIGHTS:
        d = np.hypot(xx-cx, yy-cy)
        y = np.where(d <= r, 255, np.where(d <= r+2, np.maximum(y, 255-(d-r)*60), y))
    x0, y0, x1, y1 = WINDOW
    y[y0:y1, x0:x1] = 255
    y[y0:y1, (x0+x1)//2-MULLION:(x0+x1)//2+MULLION] = 40
    y[(y0+y1)//2-MULLION:(y0+y1)//2+MULLION, x0:x1] = 40
    for k in range(6):
        y[y0+60+k*12:y0+62+k*12, x0+60:x0+300] = 60
    y[:, ROOM[0]:WALL_X] = ROOM[1]
    y[:, WALL_X:] = 255
    a, b, c, d = WHITE
    y[b:d, a:c] = 236
    luma = np.round(y).astype(np.uint8)
    return pack(luma, np.full_like(luma, 128), np.full_like(luma, 128))


def dark_lamp(width=WIDTH, height=HEIGHT):
    """Small clipped lamp over a smooth Y=14..28 sky with seeded sigma=1 noise.

    Native full-resolution geometry uses an 8-pixel lamp radius; scaled small
    targets retain a minimum two-pixel source for compiled pixel checks.
    """
    rng = np.random.default_rng(20261104)
    y = np.linspace(14, 28, width)[None, :]+rng.normal(0, 1, (height, width))
    yy, xx = np.ogrid[:height, :width]
    radius = max(2, round(width*8/WIDTH))
    y[(xx-width//2)**2+(yy-height//2)**2 <= radius**2] = 255
    y = np.rint(y).astype(np.uint8)
    return pack(y, np.full_like(y, 128), np.full_like(y, 128))


def pack(y, cb, cr):
    h, w = y.shape
    p = np.zeros((h, w//2, 4), np.uint8)
    p[:, :, 0], p[:, :, 1] = y[:, 0::2], y[:, 1::2]
    p[:, :, 2] = (cb[:, 0::2].astype(int)+cb[:, 1::2]+1)//2
    p[:, :, 3] = (cr[:, 0::2].astype(int)+cr[:, 1::2]+1)//2
    return p


def from_image(path):
    im = Image.open(path).convert('YCbCr')
    if im.size != (WIDTH, HEIGHT):
        im = im.resize((WIDTH, HEIGHT), Image.LANCZOS)
    a = np.asarray(im)
    return pack(a[..., 0], a[..., 1], a[..., 2])


def to_image(p):
    h, pairs, _ = p.shape
    y = p[:, :, :2].reshape(h, pairs*2)
    return Image.merge('YCbCr', [Image.fromarray(a) for a in
                                 (y, np.repeat(p[:, :, 2], 2, 1), np.repeat(p[:, :, 3], 2, 1))]).convert('RGB')


def luma(p):
    return p[:, :, :2].reshape(p.shape[0], -1).astype(np.int64)


def card_metrics(before, after):
    d = luma(after)-luma(before)
    yy, xx = np.mgrid[0:HEIGHT, 0:WIDTH]
    lo, hi = BAND
    points = []
    for cx, cy, r in LIGHTS:
        dist = np.hypot(xx-cx, yy-cy)-r
        points.append(float(d[(dist > lo) & (dist <= hi)].mean()))
    wall = d[(xx >= WALL_X-hi) & (xx < WALL_X-lo) & (yy > 300) & (yy < HEIGHT-300)]
    x0, y0, x1, y1 = WINDOW
    wd = np.hypot(np.maximum(0, np.maximum(x0-xx, xx-x1)), np.maximum(0, np.maximum(y0-yy, yy-y1)))
    cx = (x0+x1)//2
    mullion = luma(after)[y0+100:y1-100, cx-MULLION+2:cx+MULLION-2]
    a, b, c, e = WHITE
    dx0, dy0, dx1, dy1 = DARK
    return dict(points=[round(v, 3) for v in points], points_mean=round(float(np.mean(points)), 3),
                wall=round(float(wall.mean()), 4), wall_changed=int((wall != 0).sum()),
                window=round(float(d[(wd > lo) & (wd <= hi)].mean()), 3),
                mullion_luma=round(float(mullion.mean()), 2),
                white_patch=round(float(np.abs(d[b:e, a:c]).mean()), 4),
                dark_far=round(float(np.abs(d[dy0:dy1, dx0:dx1]).mean()), 4), max=int(d.max()))


# Taylor's kitchen frame (212CNCV3.JSN.JPG): the fridge door with its magnets.
FRIDGE = (1020, 330, 2310, 990)


def kitchen_metrics(before, after):
    d = luma(after)-luma(before)
    x0, y0, x1, y1 = FRIDGE
    region = np.abs(d[y0:y1, x0:x1])
    return dict(fridge_mean_abs=round(float(region.mean()), 4), fridge_max=int(region.max()),
                changed_percent=round(float(100*(d != 0).mean()), 3), max=int(d.max()),
                mean_abs=round(float(np.abs(d).mean()), 4))


def emitter(kind):
    """Black-field shape/density review fixtures at the full shot resolution."""
    y = np.zeros((HEIGHT, WIDTH), np.uint8)
    cx, cy = WIDTH//2, HEIGHT//2
    if kind == 'square':
        y[cy-16:cy+16, cx-16:cx+16] = 255
    elif kind == 'rectangle':
        y[cy-16:cy+16, cx-128:cx+128] = 255
    elif kind == 'many-sources':
        for yy in range(64, HEIGHT, 128):
            for xx in range(64, WIDTH, 128):
                y[yy:yy+8, xx:xx+8] = 255
    else:
        raise ValueError(kind)
    return pack(y, np.full_like(y, 128), np.full_like(y, 128))
