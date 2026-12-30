"""Compare XP5 edge captions, and every glyph, against the complete uncompressed font."""

import ctypes as ct

import numpy as np

from decomp.mods.lib.film_border.tests import film_border_host as host
from tools.ctest.ninja import HostBuilder, HostLink, HostObject


def test_numbered_captions():
    flags = ("-fPIC", "-O2", "-fno-strict-aliasing")
    includes = (host.LIB / "include", host.LIB / "print/include", host.LIB.parent / "color/include")
    objects = tuple(HostObject(host.LIB / name, flags, includes, optional_warnings=False)
                    for name in ("font.c", "smooth.c", "print/edge_font.generated.c"))
    path = HostBuilder(host.ROOT, cc="cc").build_library(HostLink("numbered_captions", objects))
    reference, compact = host.build(), ct.CDLL(str(path))
    compact.font = host.Font.in_dll(compact, "FM_Border_edge_font")
    compact.FM_Border_smooth_text.argtypes = reference.FM_Border_smooth_text.argtypes
    compact.FM_Border_smooth_text.restype = None
    captions = [f"\x01 {index} FUJIFILM \x01 {index}A" for index in range(1, 37)]
    captions += ["ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "0123456789", "-./:+'#&()!\x01"]
    for caption in (text.encode("ascii") for text in captions):
        for cap in (13, 26, 39):
            images = []
            for library in (reference, compact):
                pixels = np.full((64, 2048), 0xa7, np.uint8)
                raster = host.Raster(library, pixels.ctypes.data, 1024, 64, 2048)
                library.FM_Border_smooth_text(ct.byref(raster), 3, 6, caption,
                                              cap, 1023, 0x3befdce4, 193)
                images.append(pixels)
            assert np.any(images[0] != 0xa7)
            np.testing.assert_array_equal(*images)
