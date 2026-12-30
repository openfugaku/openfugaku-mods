#!/usr/bin/env python3
"""X100F 2.12 STOCK artwork for the films its stock has none for: Neutral and LEICA X.

The X70 cuts these icons from its own canister templates at build time
(lib/films/film_icons.py: Neutral = MONOCHROME with the identity line, LEICA X =
MONOCHROME + R with an L and an X in the subscript notch). The X100F's firmware
is not available to a card build, so here the cut is planned once from the
X100F 2.12 templates and replayed on the camera (stock_art.c):

- which subpaths of each template path are the old letters (dropped), and how
  many subpaths and segments each path has (the camera refuses a template that
  differs, and keeps the donor icon);
- our letters, drawn by film_icons.py in the stock letter box, wound as
  film_icons.Template.icon winds them, as int16 points in 1/64 units, and the
  path each one joins.

No stock bytes or stock coordinates are written: the canister, sprockets,
paints and outline are copied from the camera's own template at run time.

    python3 decomp/mods/lib/films/icon-packs/xpp/stock_art.py            # write (needs x100f-212)
    python3 decomp/mods/lib/films/icon-packs/xpp/stock_art.py --check
    python3 decomp/mods/lib/films/icon-packs/xpp/stock_art.py --ram RAM --preview DIR
"""
import argparse
import math
import struct
from pathlib import Path

HERE = Path(__file__).resolve().parent
FILMS = HERE.parents[1]
ROOT = HERE.parents[5]
from decomp.mods.lib.films import film_icons as fi  # noqa: E402
from tools.gvff import COORD_COUNTS, GVFF  # noqa: E402

OUTPUT = HERE / 'stock_art.generated.c'
ICON_TABLE = 0x341648                     # x100f-212 icon records (icon_data's main table)
POINT = 64
MONOCHROME = (0xff00054a, 0xff0004de, 0xff000549)     # picker 36x36, Q 80x48, I.Q. row value strip 150x42
MONOCHROME_R = (0xff00054e, 0xff0004e0, 0xff00054d)
# (slug, template, main letter, subscript letter): film_icons.DESIGNS' Neutral and LEICA X.
DESIGNS = [('neutral', MONOCHROME, fi.identity, None),
           ('leica-x', MONOCHROME_R, fi.letter_l, fi.letter_x)]
STYLES = ('picker', 'q', 'value')


def ram_blobs(ram):
    def read(key):
        _, _, _, data = struct.unpack_from('<HHII', ram, ICON_TABLE + 12 * (key - 0xff000000))
        return GVFF.parse(ram[data:data + 0x4000]).serialize()
    return read


def firmware_blobs():
    from decomp.mods.lib.films import generate
    return ram_blobs(generate.Body('x100f-212').ram)


# A value strip's canister sits at the strip's left, in a box about as wide as the strip is tall: film_icons.Template
# finds letters by fractions of the icon's width, so it plans a strip from that box (the bounds word only; the plan
# keeps subpath choices and our letters' points, never the bounds).
VALUE_ART_WIDTH = 44.0


def template(read, key):
    class Entry:
        def read(self, _firmware):
            blob = read(key)
            if key in (MONOCHROME[2], MONOCHROME_R[2]):
                blob = bytearray(blob)
                x0 = struct.unpack_from('<f', blob, 0x28)[0]
                struct.pack_into('<f', blob, 0x30, x0 + VALUE_ART_WIDTH)
                blob = bytes(blob)
            return blob
    fi.catalog = lambda _firmware: {key: Entry()}
    return fi.Template(None, key)


def plan(read, slug, keys, main, sub, style):
    """One icon's replay plan: film_icons.Template.icon, recorded as subpath choices."""
    t = template(read, keys[STYLES.index(style)])
    letter_box = template(read, MONOCHROME[STYLES.index(style)]).main
    replaced = [(b, letter) for b, letter in ((t.main, main(*letter_box)),
                                              (t.sub, sub(*t.sub) if sub else None)) if letter is not None]

    def owner(ring):
        x0, y0, x1, y1 = fi._bounds(ring)
        for index, ((bx0, by0, bx1, by1), _) in enumerate(replaced):
            if bx0 - 0.6 <= x0 and x1 <= bx1 + 0.6 and by0 - 0.6 <= y0 and y1 <= by1 + 0.6:
                return index
        return None

    paths = t.vector.paths[1:]
    home = {}
    for p, path in enumerate(paths):
        for ring in fi._rings(path):
            index = owner(ring)
            x0, y0, x1, y1 = fi._bounds(ring)
            if index is not None and (x1 - x0) * (y1 - y0) > home.get(index, (0, None))[0]:
                home[index] = ((x1 - x0) * (y1 - y0), p)
    shape = []          # per path: (subpaths, segments)
    drops = []          # (path, subpath)
    letters = []        # (path, [ring points int16])
    for p, path in enumerate(paths):
        rings = fi._rings(path)
        shape.append((len(rings), len(path.segments)))
        outer = None
        for r, ring in enumerate(rings):
            if owner(ring) is None:
                if outer is None or abs(fi._signed_area(ring)) > abs(fi._signed_area(outer)):
                    outer = ring
            else:
                drops.append((p, r))
        for index in sorted(i for i in home if home[i][1] == p):
            holed = outer is not None and fi.Polygon(outer).buffer(0.01).contains(replaced[index][1])
            exterior = -math.copysign(1, fi._signed_area(outer)) if holed else 1
            for part in fi._parts(replaced[index][1].simplify(fi.SIMPLIFY)):
                for number, ring in enumerate([part.exterior, *part.interiors]):
                    points = list(ring.coords)[:-1]
                    sign = exterior if number == 0 else -exterior
                    if math.copysign(1, fi._signed_area(points)) != sign:
                        points.reverse()
                    letters.append((p, [(round(x * POINT), round(y * POINT)) for x, y in points]))
    if set(home) != set(range(len(replaced))):
        raise ValueError(f'{slug} {style}: a replaced letter has no stock subpaths')
    return dict(slug=slug, style=style, key=keys[STYLES.index(style)], shape=shape, drops=drops, letters=letters)


def plans(read):
    return [plan(read, slug, keys, main, sub, style) for slug, keys, main, sub in DESIGNS for style in STYLES]


def replay(blob, entry):
    """The camera's build (stock_art.c), for previews and checks."""
    vector = GVFF.parse(blob)
    records = [vector.paths[0]]
    for p, path in enumerate(vector.paths[1:]):
        segments, coordinates, at, r = [], [], 0, -1
        for segment in path.segments:
            values = list(path.coordinates[at:at + COORD_COUNTS[segment]])
            at += COORD_COUNTS[segment]
            r += segment == 2
            if (p, r) not in entry['drops']:
                segments.append(segment)
                coordinates += values
        for q, ring in entry['letters']:
            if q == p:
                segments += [2] + [4] * (len(ring) - 1) + [0]
                coordinates += [v for x, y in ring for v in (x / POINT, -y / POINT)]
        if segments:        # a path left with no subpaths is dropped (film_icons.Template.icon)
            records.append(path.with_geometry(bytes(segments), coordinates))
    return GVFF(vector.header, [], vector.paints, records).serialize()


def render_c(entries):
    lines = ['/* Generated by decomp/mods/lib/films/icon-packs/xpp/stock_art.py from the X100F 2.12',
             ' * MONOCHROME templates and film_icons.py letters. Do not edit. No stock bytes. */',
             '#include "film_stock_art.h"', '']
    points = []
    rings = []
    for e in entries:
        e['ring'] = len(rings)
        for path, ring in e['letters']:
            rings.append((path, len(ring), len(points) // 2))
            points += [v for xy in ring for v in xy]
    lines.append('static const short points[] = {')
    for i in range(0, len(points), 16):
        lines.append('    ' + ', '.join(str(v) for v in points[i:i + 16]) + ',')
    lines += ['};', '', 'const struct film_stock_ring film_stock_rings[] = {']
    for path, count, at in rings:
        lines.append(f'    {{{path}, {count}, &points[{2 * at}]}},')
    lines += ['};', '', f'const struct film_stock_art film_stock_art[FILM_STOCK_ART_COUNT] = {{']
    for e in entries:
        shape = ', '.join(f'{{{n}, {s}}}' for n, s in e['shape'])
        drops = ', '.join(f'{{{p}, {r}}}' for p, r in e['drops'])
        lines.append(f'    /* {e["slug"]} {e["style"]} */')
        lines.append(f'    {{{e["key"]:#x}u, {len(e["shape"])}, {{{shape}}}, {len(e["drops"])}, {{{drops}}},')
        lines.append(f'     {e["ring"]}, {len(e["letters"])}}},')
    lines += ['};', '']
    return '\n'.join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--ram', type=Path, help='an x100f-212 RAM image instead of the registered firmware')
    parser.add_argument('--preview', type=Path)
    args = parser.parse_args()
    read = ram_blobs(args.ram.read_bytes()) if args.ram else firmware_blobs()
    entries = plans(read)
    if args.preview:
        from tools.gvff import render
        args.preview.mkdir(parents=True, exist_ok=True)
        for e in entries:
            blob = replay(read(e['key']), e)
            render(GVFF.parse(blob), args.preview / f'stock-{e["slug"]}-{e["style"]}.png', scale=6,
                   background=(40, 40, 40, 255))
            print(e['slug'], e['style'], len(blob), 'bytes')
    text = render_c(entries)
    if args.check:
        if not OUTPUT.exists() or OUTPUT.read_text() != text:
            raise SystemExit('stale: ' + OUTPUT.name)
        return
    if not args.preview:
        OUTPUT.write_text(text)


if __name__ == '__main__':
    main()
