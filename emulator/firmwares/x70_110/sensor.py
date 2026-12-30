"""Declared X70 RGB-light to X-Trans sensor input, independent of guest settings.

Linear sRGB stands in for camera primaries. The zero-black response matches
host_film_scene's fixed reference white; no optical/spectral calibration is
claimed. U16 samples retain the signal lost by the former luma-only U12 input.
The declared CFA origin anchors the RAF tile within the external clock raster;
it is independent of whichever input window the guest subsequently selects.
"""
import numpy as np

from emulator.film_demosaic import XTRANS
from emulator.sensor_capture_dma import SensorCaptureDMA, PROFILE as DMA_PROFILE

PROFILE = 'x70-declared-linear-srgb-xtrans-u16-sensor'
REFERENCE_WHITE = (606, 302, 421)


class X70SensorCaptureDMA(SensorCaptureDMA):
    def __init__(self, board, *, profile, cfa_origin=(0, 0), **options):
        if profile != PROFILE:
            raise ValueError('X70 sensor requires its declared X-Trans response')
        super().__init__(board, profile=DMA_PROFILE, **options)
        if (type(cfa_origin) not in (tuple, list) or len(cfa_origin) != 2
                or any(type(value) is not int for value in cfa_origin)
                or not 0 <= cfa_origin[0] < self.width or not 0 <= cfa_origin[1] < self.height):
            raise ValueError('Sensor CFA origin must be an explicit coordinate in its clock raster')
        # Reference tile origin in the external clock raster, independent of
        # the programmed DMA window. Leading clocks need not be photo sites.
        self.cfa_origin = tuple(cfa_origin)
        self.profile = profile
        self.rgb_frame = None

    def set_frame(self, pixels, *, width, height):
        super().set_frame(pixels, width=width, height=height)
        self.rgb_frame = None

    def set_rgb_frame(self, rgb, *, width, height):
        if (type(rgb) is not bytes or type(width) is not int or type(height) is not int
                or min(width, height) < 1 or width*height > 32_000_000 or len(rgb) != width*height*3):
            raise ValueError('External RGB sensor input has invalid dimensions or byte count')
        self.rgb_frame = dict(pixels=rgb, width=width, height=height)

    def _frame_pixels(self):
        if self.rgb_frame is None:
            return super()._frame_pixels()
        rgb, width, height = (self.rgb_frame[k] for k in ('pixels', 'width', 'height'))
        pixels = np.frombuffer(rgb, np.uint8).reshape(height, width, 3)
        srgb = np.arange(256, dtype=float)/255
        linear = np.where(srgb <= .04045, srgb/12.92, ((srgb+.055)/1.055)**2.4)
        response = np.rint(linear[:, None]*4095*4*256/REFERENCE_WHITE).astype('<u2')
        xs = np.arange(self.width)*width//self.width
        # Work a row at a time rather than allocate a full-sensor RGB image.
        output = np.empty((self.height, self.width), dtype='<u2')
        for y in range(self.height):
            channels = XTRANS[(y-self.cfa_origin[1]) % 6,
                              (np.arange(self.width)-self.cfa_origin[0]) % 6]
            values = pixels[y*height//self.height, xs, channels]
            output[y] = response[values, channels]
        return output.tobytes()

    def snapshot(self):
        return dict(super().snapshot(), cfa_origin=list(self.cfa_origin))
