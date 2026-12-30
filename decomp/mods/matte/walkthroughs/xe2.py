"""MATTE on the X-E2 4.11 stock shooting menu."""
from .other_bodies import _install

# IMAGE QUALITY's stock row key; MATTE follows it.
page, white, color, border, fit, ratio, off = _install('X-E2', (4896, 3264), 0x3d)
