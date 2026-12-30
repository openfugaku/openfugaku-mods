#!/usr/bin/env python3
"""Draw the golden spiral of each corner for the landscape and portrait canvases."""
import argparse
from pathlib import Path

from decomp.mods.lib.framing import icons


def spirals():
    for corner, rotation, mirror, portrait_rotation, portrait_mirror in icons.SPIRAL_CORNERS:
        name = 'FM_CanvasGuides_spiral_' + corner
        yield name + '_landscape', icons.golden_spiral_guide(640, 396, rotation, mirror)
        yield name + '_portrait', icons.golden_spiral_guide(396, 640, portrait_rotation, portrait_mirror)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', required=True, type=Path)
    icons.generate(parser.parse_args().out, spirals())
