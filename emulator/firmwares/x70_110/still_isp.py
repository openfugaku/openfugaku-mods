"""X70 still color from addressed RAW pixels and uploaded ISP registers.

Nearest same-color X-Trans reconstruction is a declared spatial approximation.
The flat color path uses the measured WB/exposure, table, matrix, tone and
chroma encodings.
No live-view image, software state or sensor-owner side channel is consumed.
"""
import numpy as np

from emulator import film_stage
from emulator.film_demosaic import XTRANS
from emulator.hardware import UnsupportedDevice
from emulator.still_isp import StillISPControl, PROFILE as DMA_PROFILE
from emulator.still_processing_scene import geometry_plan, PROFILE as GEOMETRY_PROFILE

PROFILE = 'x70-register-xtrans-nearest-film-color-declared-spatial'


def _nearest():
    offsets = np.empty((6, 6, 3, 2), dtype=int)
    for y in range(6):
        for x in range(6):
            for color in range(3):
                _, dy, dx = min((dy*dy+dx*dx, dy, dx)
                    for dy in range(-3, 4) for dx in range(-3, 4)
                    if XTRANS[(y+dy) % 6, (x+dx) % 6] == color)
                offsets[y, x, color] = (dy, dx)
    return offsets


NEAREST = _nearest()


class X70StillISPControl(StillISPControl):
    def __init__(self, board, *, profile, **options):
        if profile != PROFILE:
            raise ValueError('X70 still ISP requires its declared color model')
        super().__init__(board, profile=DMA_PROFILE, **options)
        self.profile = profile

    def _render_rows(self, source, **geometry):
        plan = geometry_plan(**geometry, profile=GEOMETRY_PROFILE)
        src, out = plan['source'], plan['output']
        # The input window contains the active sensor raster. Reconstruct only
        # addressed DMA pixels; padding and any host RGB input are inaccessible.
        raster = np.frombuffer(source, np.uint8).reshape(src['height'], src['stride_bytes'])
        active = raster[:, :src['active_row_bytes']]
        if src['packed']:
            pairs = active.reshape(src['height'], src['width']//2, 3).astype(np.uint16)
            raw = np.empty((src['height'], src['width']), np.uint16)
            raw[:, 0::2] = pairs[:, :, 0] | (pairs[:, :, 1] & 15) << 8
            raw[:, 1::2] = pairs[:, :, 1] >> 4 | pairs[:, :, 2] << 4
        else:
            raw = np.ascontiguousarray(active).view('<u2')
        if src['width'] < 6 or src['height'] < 6:
            raise UnsupportedDevice('X70 still ISP requires at least one complete X-Trans tile')
        r = self.registers
        black = [v for a in range(0xfff38004, 0xfff38014, 4)
                 for v in (r[a] >> 16 & 8191, r[a] & 8191)]
        if len(set(black)) != 1:
            raise UnsupportedDevice('X70 still ISP: unequal CFA black slots are unmodeled')
        gains = np.array([r[0xfff38054] >> 16 & 32767, r[0xfff38054] & 32767,
                          r[0xfff38058] >> 16 & 32767], dtype=np.int64)
        exposure = r[0xfff38058] & 4095
        if not gains.all() or not exposure:
            raise UnsupportedDevice('X70 still ISP: WB/exposure gains are not programmed')
        words = {o: r[film_stage.STILL_BASE+film_stage.still_offset(o)] for o in film_stage.MODEL_WORDS}
        # Retain the existing declared full-field nearest geometry. Optical
        # warp, spatial NR, sharpening, shading and dither remain unmodeled.
        xs = np.arange(out['width'])*src['width']//out['width']
        ys = np.arange(out['height'])*src['height']//out['height']
        rows = []
        for first in range(0, out['height'], 16):
            sy = ys[first:first+16, None]
            offsets = NEAREST[sy % 6, xs[None, :] % 6]
            yy = sy[:, :, None]+offsets[:, :, :, 0]
            xx = xs[None, :, None]+offsets[:, :, :, 1]
            # Extend by whole CFA periods so border samples retain their colour.
            yy = np.where(yy < 0, yy+6, np.where(yy >= src['height'], yy-6, yy))
            xx = np.where(xx < 0, xx+6, np.where(xx >= src['width'], xx-6, xx))
            rgb = raw[yy, xx].astype(np.int64)
            w = np.clip((np.maximum(rgb-black[0], 0)*gains*exposure) >> 16, 0, 16383)
            y, cb, cr = film_stage.develop(words, w)
            packed = film_stage.pack_yycbcr(y, cb.astype(float)-128, cr.astype(float)-128)
            size = out['active_row_bytes']
            rows.extend((out['address']+(first+i)*out['stride_bytes'], packed[i*size:(i+1)*size])
                        for i in range(len(sy)))
        return dict(rows=tuple(rows))
