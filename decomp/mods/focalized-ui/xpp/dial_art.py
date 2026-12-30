"""Strokes for DIAL SETTING's drawings of a camera's dials, levers and top view.

Every drawing is made here from coordinates: thin outlines in the wire-frame
style of the Fn page, over plain faces. `dial_art.c` draws them, turning the
shapes marked `turns` about the drawing's pivot.

A camera's own file (dial_art_xt20.py) draws its body and levers with these and
calls `main`; the target names the result in XPP_CONTROLS_DIAL_ART.
"""
import argparse
import math
from pathlib import Path

UNIT = 16                       # sub-pixels of a coordinate
FLATNESS = 0.25                 # pixels an outline may stray from its curve
LINE, FACE, CAP = 'LINE', 'FACE', 'CAP'


class Drawing:
    def __init__(self, name, width, height, pivot=(0, 0), scale=1.0, origin=(0, 0)):
        self.name, self.width, self.height, self.pivot = name, width, height, pivot
        self.scale, self.origin, self.shapes, self.turning = scale, origin, [], False

    def at(self, x, y):
        return self.origin[0] + self.scale * x, self.origin[1] + self.scale * y

    def add(self, kind, paint, points, width=0.0, values=()):
        self.shapes.append((kind, paint, self.turning, points, width, values))

    def stroke(self, points, closed=True, width=1.0):
        points = [self.at(*p) for p in points]
        self.add('LINE', LINE, thinned(points + points[:1] if closed else points), width)

    def box(self, x0, y0, x1, y1, r):
        self.stroke(rounded([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], r))

    def ring(self, cx, cy, r, width=1.0):
        """A circle whose line lies just inside `r`."""
        self.add('RING', LINE, [self.at(cx, cy)], width, (r * self.scale - width / 2,))

    def notches(self, cx, cy, r0, r1, count, width=0.8):
        self.add('NOTCHES', LINE, [self.at(cx, cy)], width,
                 (r0 * self.scale - width / 2, r1 * self.scale + width / 2, count))

    def disc(self, cx, cy, r, paint):
        self.add('DISC', paint, [self.at(cx, cy)], 0, (r * self.scale,))

    def shape(self, points, paint):
        """A filled outline every point of which its first point can see."""
        self.add('SHAPE', paint, [self.at(*p) for p in points])


def thinned(points):
    """The outline without the points nobody would miss: the driver's queue
    holds few triangles, and each segment costs four."""
    if len(points) < 3:
        return points
    (x0, y0), (x1, y1) = points[0], points[-1]
    length = math.dist(points[0], points[-1])

    def off(p):
        if length < 1e-6:
            return math.dist(p, points[0])
        return abs((x1 - x0) * (p[1] - y0) - (y1 - y0) * (p[0] - x0)) / length
    far = max(range(1, len(points) - 1), key=lambda i: off(points[i]))
    if off(points[far]) <= FLATNESS:
        return [points[0], points[-1]]
    return thinned(points[:far + 1])[:-1] + thinned(points[far:])


def rounded(points, r):
    """A closed outline with rounded corners."""
    out = []
    for i, p1 in enumerate(points):
        p0, p2 = points[i - 1], points[(i + 1) % len(points)]
        a = math.atan2(p0[1] - p1[1], p0[0] - p1[0])
        b = math.atan2(p2[1] - p1[1], p2[0] - p1[0])
        rr = min(r, math.dist(p0, p1) / 2.2, math.dist(p2, p1) / 2.2)
        s = (p1[0] + rr * math.cos(a), p1[1] + rr * math.sin(a))
        e = (p1[0] + rr * math.cos(b), p1[1] + rr * math.sin(b))
        steps = 8 if rr > 20 else 4 if rr > 4 else 2
        out += [tuple((1 - t) ** 2 * s[k] + 2 * (1 - t) * t * p1[k] + t * t * e[k] for k in (0, 1))
                for t in (n / steps for n in range(steps + 1))]
    return out


def polar(centre, r, degrees):
    a = math.radians(degrees)
    return centre[0] + r * math.cos(a), centre[1] + r * math.sin(a)


def edge_dial(d, x0, y0, x1, y1):
    """A command dial seen edge-on from above."""
    d.box(x0, y0, x1, y1, 3)
    for x in range(x0 + 5, x1 - 3, 5):
        d.stroke([(x, y0 + 2), (x, y1 - 2)], closed=False, width=0.8)


def dial():
    d = Drawing('dial', 268, 268, pivot=(134, 134))
    d.disc(134, 134, 131.5, FACE)
    d.ring(134, 134, 132)
    d.ring(134, 134, 124)
    d.turning = True
    d.notches(134, 134, 124.5, 131.5, 72, width=1.1)
    return d


BODY_SIZE = (416, 300)          # the overview's room for the body


def render(source, body, levers):
    points, shapes, drawings = [], [], []
    if (body.width, body.height) != BODY_SIZE:
        raise ValueError(f'The body drawing is not {BODY_SIZE}')
    for index, d in enumerate((body, dial(), *levers)):
        first = len(shapes)
        for kind, paint, turning, path, width, values in d.shapes:
            values = [round(v * UNIT) for v in values[:2]] + [int(v) for v in values[2:]]
            values += [0] * (3 - len(values))
            shapes.append('{DIAL_%s, DIAL_%s, %d, %d, %d, %d, {%s}}' % (
                kind, paint, turning, round(width * UNIT), len(points), len(path), ', '.join(map(str, values))))
            points += [(round(x * UNIT), round(y * UNIT)) for x, y in path]
        drawings.append('[%d] = {%d, %d, %d, %d, %d, %d}' % (
            index, d.width, d.height, d.pivot[0], d.pivot[1], first, len(shapes) - first))
    if max(abs(v) for p in points for v in p) > 32767 or len(points) > 65535:
        raise ValueError('A drawing leaves its coordinate range')
    lines = ['/* Written by %s; coordinates in 1/%d pixel. */' % (source, UNIT),
             '#define DIAL_ART_UNIT %d' % UNIT, 'static const short dial_points[][2] = {']
    for i in range(0, len(points), 10):
        lines.append('    ' + ' '.join('{%d, %d},' % p for p in points[i:i + 10]))
    lines += ['};', 'static const struct dial_shape dial_shapes[] = {'] + ['    %s,' % s for s in shapes]
    lines += ['};', 'static const struct dial_drawing dial_drawings[] = {'] + ['    %s,' % s for s in drawings]
    return '\n'.join(lines + ['};', ''])


def main(file, body, levers):
    """Write or check FILE's drawings beside it, as `<file>.generated.h`."""
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--write', action='store_true')
    mode.add_argument('--check', action='store_true')
    source, text = Path(file).resolve(), render(Path(file).name, body, levers)
    out = source.with_suffix('.generated.h')
    if parser.parse_args().write:
        out.write_text(text)
    elif out.read_text() != text:
        raise SystemExit(f'{out.name} differs from {source.name}')
    print(out.name, len(text), 'bytes')
