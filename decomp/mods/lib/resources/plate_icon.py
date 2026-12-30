"""Setting icons in the stock plate template: a rounded plate with the motif cut out.

Stock X70 setting icons (WIRELESS COMMUNICATION, SHUTTER TYPE, DIGITAL
TELE-CONV.) ink a 44x30 LCD rounded plate, about 3 px corner radius, with the
pictogram knocked out of it. In overlay units that is a 39x30 plate in the 40x30
setting-icon cell (ICON-DESIGN.md). Motifs are shapely geometry in top-left cell
units; their union becomes holes of one even-odd path, so the background shows
through exactly as it does in stock knockout badges.
"""
from pathlib import Path
import struct

import shapely
from shapely.geometry import Polygon, box as shapely_box

ROOT = Path(__file__).resolve().parents[4]
from tools.gvff import GVFF, Paint, PathRecord

CELL = (40, 30)
PLATE = (0.0, 0.0, 39.0, 30.0)  # x, y, width, height in the cell
RADIUS = 3.0
# Motifs keep this clear plate margin, like the stock pictograms.
SAFE = (4.0, 3.5, 35.0, 26.5)  # left, top, right, bottom
EVEN_ODD = 0x1900
KAPPA = 0.5523


def _word(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def rectangle(x, y, width, height):
    return shapely_box(x, y, x + width, y + height)


def ring(x, y, width, height, weight):
    """An outline rectangle of the given stroke weight."""
    return rectangle(x, y, width, height).difference(
        rectangle(x + weight, y + weight, width - 2 * weight, height - 2 * weight))


def disc(cx, cy, radius):
    return shapely.Point(cx, cy).buffer(radius, quad_segs=16)


def polygon(points):
    return Polygon(points)


def _plate_contour(height):
    """Rounded-rectangle MOVE/LINE/CUBIC/CLOSE contour in GVFF y-up units."""
    x0, y0, w, h = PLATE
    x1, y1, r = x0 + w, y0 + h, RADIUS
    k = r * KAPPA
    # Top-left authored points, converted to y-up at the end.
    segments = [2, 4, 12, 4, 12, 4, 12, 4, 12, 0]
    points = [
        (x0 + r, y0), (x1 - r, y0),
        (x1 - r + k, y0), (x1, y0 + r - k), (x1, y0 + r),
        (x1, y1 - r),
        (x1, y1 - r + k), (x1 - r + k, y1), (x1 - r, y1),
        (x0 + r, y1),
        (x0 + r - k, y1), (x0, y1 - r + k), (x0, y1 - r),
        (x0, y0 + r),
        (x0, y0 + r - k), (x0 + r - k, y0), (x0 + r, y0),
    ]
    coordinates = [value for x, y in points for value in (x, height - y)]
    return segments, coordinates


def _rings(geometry):
    if geometry.is_empty:
        return []
    polygons = list(geometry.geoms) if hasattr(geometry, 'geoms') else [geometry]
    rings = []
    for poly in polygons:
        rings.append(list(poly.exterior.coords)[:-1])
        rings += [list(interior.coords)[:-1] for interior in poly.interiors]
    return rings


def plate_icon(*motifs):
    """GVFF for one setting icon: the plate with the union of motifs cut out."""
    width, height = CELL
    motif = shapely.union_all(motifs)
    left, top, right, bottom = motif.bounds
    if left < SAFE[0] - 1e-6 or top < SAFE[1] - 1e-6 or right > SAFE[2] + 1e-6 or bottom > SAFE[3] + 1e-6:
        raise ValueError(f'motif {motif.bounds} leaves the plate margin {SAFE}')
    segments, coordinates = _plate_contour(height)
    for ring_points in _rings(motif):
        segments += [2] + [4] * (len(ring_points) - 1) + [0]
        coordinates += [value for x, y in ring_points for value in (x, height - y)]
    record = PathRecord([2, 0, 1, 0, 0, 0x29a, EVEN_ODD, 0x1800, 0x1700, _word(1.0), _word(10), 0, 0],
                        b'', b'', b'', 0).with_geometry(bytes(segments), coordinates)
    paints = [Paint([0, 0x1b00, 0, 0, 0, _word(1), 0, 0, 0])]
    header = struct.pack('<10I4f', 0x46465647, 0, 0x10002, 0, 56,
                         1, len(paints), 0, 0x29a, 0, 0, height, width, 0)
    return GVFF(header, [], paints, [record])


# Motif stroke weight: the stock knockouts read at about 2.5 LCD px.
WEIGHT = 2.2


def aspect_motif():
    """ASPECT RATIO: landscape and portrait frames crossing."""
    return shapely.union_all([ring(5.0, 9.0, 29.0, 12.0, WEIGHT), ring(12.5, 4.0, 14.0, 22.0, WEIGHT)])


def surround_motif():
    """SURROUND VIEW: a screen whose picture band leaves a surround above and below."""
    return shapely.union_all([ring(4.5, 4.0, 30.0, 22.0, WEIGHT), rectangle(8.7, 10.5, 21.6, 9.0)])


def crop_motif():
    """SHAPE & ASPECT: a frame with crop marks extending past its corners."""
    x0, y0, x1, y1, tick = 9.0, 7.5, 30.0, 22.5, 4.0
    marks = [ring(x0, y0, x1 - x0, y1 - y0, 2.0)]
    for y in (y0, y1 - 2.0):
        marks += [rectangle(x0 - tick, y, tick, 2.0), rectangle(x1, y, tick, 2.0)]
    for x in (x0, x1 - 2.0):
        marks += [rectangle(x, y0 - tick + 0.5, 2.0, tick - 0.5), rectangle(x, y1, 2.0, tick - 0.5)]
    return shapely.union_all(marks)


MOTIFS = {'aspect': aspect_motif, 'surround': surround_motif, 'crop': crop_motif}


if __name__ == '__main__':
    import argparse
    from tools.gvff import render
    parser = argparse.ArgumentParser(description='Render every plate icon for review.')
    parser.add_argument('--preview', required=True, type=Path)
    args = parser.parse_args()
    args.preview.mkdir(parents=True, exist_ok=True)
    for name, motif in MOTIFS.items():
        render(plate_icon(motif()).serialize(), args.preview / f'{name}.png', scale=8, background=(40, 40, 40, 255))
