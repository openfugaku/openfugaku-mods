"""Ratio values and independently declared native formats for ARM tests."""
def ratio(width, height):
    return width | height << 16

PRESET_DIMENSIONS = ((17,6),(65,24),(47,20),(16,9),(3,2),(4,3),(5,4),(7,6),(1,1))
PRESETS = tuple(ratio(*value) for value in PRESET_DIMENSIONS)
# Presets that start disabled until enabled_aspect_ratios lists them.
OPTIONAL = (ratio(239,100), ratio(37,20))
NATIVE = {ratio(3,2):1, ratio(16,9):2, ratio(1,1):3}
