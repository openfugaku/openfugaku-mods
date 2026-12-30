"""Compile our own SVG artwork into an icon-font (FDL) glyph program.

The source is an SVG with `viewBox="0 0 256 256"`: the glyph's normalized
1/256-em square, top-left origin, y down. Its `<path>` children fill black
and hold line-only subpaths, each one convex polygon. Overlapping polygons
fill as their union, so a bracket is three bars and an arrow a shaft and
two head bars. Every polygon becomes one paired-edge group of
`tools.fdl.encode_groups`; nothing is copied from a stock font.

    .venv/bin/python -m tools.fdl_from_svg GLYPH.svg
"""
from pathlib import Path
import xml.etree.ElementTree as ET

from tools.fdl import encode_groups
from tools.gvff_from_svg import CLOSE, INKS, LINE, MOVE, SvgError, path_segments

EM = 256


def _polygons(data):
    polygon = None
    for segment, points in path_segments(data):
        if segment == MOVE:
            if polygon:
                yield polygon
            polygon = [points[0]]
        elif segment == LINE:
            polygon.append(points[0])
        elif segment == CLOSE:
            if polygon:
                yield polygon
            polygon = None
        else:
            raise SvgError('FDL glyph subpaths are line-only polygons')
    if polygon:
        yield polygon


def _group(points):
    """A convex polygon as two monotone edge chains between its extreme points."""
    points = [(round(y), round(x)) for x, y in points]
    while len(points) > 1 and points[-1] == points[0]:
        points.pop()
    points = [p for i, p in enumerate(points) if p != points[i - 1]]
    if len(points) < 3:
        raise SvgError('FDL polygon needs three distinct points')
    turns = set()
    for i, (a, b, c) in enumerate(zip(points, points[1:] + points[:1], points[2:] + points[:2])):
        cross = (b[0] - a[0]) * (c[1] - b[1]) - (b[1] - a[1]) * (c[0] - b[0])
        if cross:
            turns.add(cross > 0)
    if len(turns) != 1:
        raise SvgError('FDL polygons must be convex: split the shape into convex parts')
    start = min(range(len(points)), key=lambda i: points[i])
    end = max(range(len(points)), key=lambda i: points[i])
    chains = []
    for step in (1, -1):
        chain, i = [], start
        while i != end:
            j = (i + step) % len(points)
            chain.append((points[i], None, points[j]))
            i = j
        chains.append(chain)
    chains.sort(key=lambda chain: sum((a[1] + b[1]) / 2 * (b[0] - a[0]) for a, _, b in chain), reverse=True)
    return chains


def compile_svg(source):
    """FDL glyph program bytes for an SVG file path or SVG text."""
    text = Path(source).read_text() if isinstance(source, Path) else source
    root = ET.fromstring(text)
    name = lambda element: element.tag.rsplit('}', 1)[-1]
    if name(root) != 'svg':
        raise SvgError('root element must be svg')
    if root.get('viewBox', '').replace(',', ' ').split() != ['0', '0', str(EM), str(EM)]:
        raise SvgError(f'FDL glyph viewBox must be "0 0 {EM} {EM}"')
    groups = []
    for element in root:
        if name(element) in ('title', 'desc'):
            continue
        if name(element) != 'path' or len(element) or set(element.attrib) - {'d', 'fill', 'id'}:
            raise SvgError('only filled path elements without transforms are supported')
        if element.get('fill', 'black').lower() not in INKS:
            raise SvgError('paths are one ink')
        for polygon in _polygons(element.get('d', '')):
            if not all(0 <= x < EM and 0 <= y < EM for x, y in polygon):
                raise SvgError('point outside the glyph square')
            groups.append(_group(polygon))
    if not groups:
        raise SvgError('no drawable paths')
    return encode_groups(groups)


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('svg', type=Path)
    print(compile_svg(parser.parse_args().svg).hex())
