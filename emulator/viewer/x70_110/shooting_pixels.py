"""Qualify shooting-display variants from the selected native OSD raster."""
from functools import lru_cache
from io import BytesIO

from PIL import Image


@lru_cache(maxsize=2)
def display_level_pixels(png, *, mode):
    # ui_overlay publishes RECMODE before its display variant is drawn. The
    # INFO panel fills the scene center; REC/CUSTOM/OSDOFF leave it mostly
    # transparent, including their focus boxes, guidelines and histogram.
    if mode not in (0, 2, 5, 8):
        raise ValueError('Unknown native shooting display variant')
    image = Image.open(BytesIO(png)).convert('RGBA')
    if image.size != (720, 480):
        raise RuntimeError('Shooting display exceeds the checked LCD geometry')
    alpha = image.crop((90, 70, 630, 390)).getchannel('A')
    histogram = alpha.histogram()
    clear_fraction = sum(histogram[:16]) / (alpha.width * alpha.height)
    passed = clear_fraction < .5 if mode == 5 else clear_fraction > .5
    # OSD_OFF may share its page metadata with a still-visible standard
    # exposure HUD during native parameter transitions. Clean view omits
    # those top-row glyphs. A two-pixel framing stroke remains permitted.
    top = image.crop((300, 8, 640, 85))
    bright = sum(min(r, g, b) > 200 and a > 200 for r, g, b, a in top.get_flattened_data())
    bright_fraction = bright / (top.width * top.height)
    if mode == 2:
        passed &= bright_fraction < .04
    return dict(kind='shooting-display', mode=mode, clear_fraction=clear_fraction,
                top_glyph_fraction=bright_fraction, passed=passed)
