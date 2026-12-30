#!/usr/bin/env python3
"""FILM ICONS packs: icon_sets.py geometry -> icon-packs/icon_packs.generated.c.

The camera draws film icons as GVFF vectors. Two full packs of them (24 films,
picker 36x36 and Q 80x48 each) would cost about 100 KB of the mod region, so
the region keeps only our geometry, compactly, and lib/films/icon-packs builds
the GVFF blobs of the selected pack on the camera's heap:

- points are int16 in 1/64 overlay units (well below one LCD pixel), after
  shapely simplification at SIMPLIFY units;
- the Q artwork is the picker artwork refitted to the Q cell (icon_sets.q_layers):
  one integer scale (1/4096) and offset (2**-18 units) per icon, applied with
  integer arithmetic so the camera and this file produce identical floats;
- the GVFF container (header, the three palette-key paints and the background
  rectangle) and the ink path record are copied at run time from the X70's own
  MONOCHROME picker/Q resources, which carry no film artwork in those bytes.
  No stock bytes are stored in the generated file.

Each ink layer becomes one path: fill = black key (the palette ink), stroke =
red key at 0.75 units (stock's outline halo), even-odd fill, exactly as the
review's gvff_export.py wrote them. build_blob() below is the reference for the
camera builder (icon-packs/icon_packs.c); test_icon_packs.py checks they agree
byte for byte.

    python3 decomp/mods/lib/films/film_icon_packs.py            # regenerate
    python3 decomp/mods/lib/films/film_icon_packs.py --check    # stale check
    python3 decomp/mods/lib/films/film_icon_packs.py --preview DIR   # GVFF + renders
"""
import argparse
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
from decomp.mods.lib.films import icon_sets  # noqa: E402

OUTPUT = HERE / 'icon-packs' / 'icon_packs.generated.c'
# (settings name, review set, menu label). Index 0 of the setting is STOCK.
PACKS = (('tiles', 'a', 'TILES'), ('frames', 'e', 'FRAMES'))
# Film icon names in lib/films' film_icon_names order, then the card-film and
# NEW FILM artwork. generate.py emits the resource ids in this same order.
SLUGS = ('provia', 'velvia', 'astia', 'classic-chrome', 'pro-neg-hi', 'pro-neg-std',
         'monochrome', 'mono-ye', 'mono-r', 'mono-g', 'sepia',
         'eterna', 'bleach-bypass', 'classic-neg', 'nostalgic-neg', 'reala-ace',
         'neutral', 'acros', 'acros-ye', 'acros-r', 'acros-g', 'leica-x', 'custom', 'new')
GEOMETRY_SLUG = {'monochrome': 'mono'}
# Stock templates: MONOCHROME picker and Q (container and ink record only).
TEMPLATES = {'picker': 0xff000426, 'q': 0xff00057e}
PREFIX = 256            # header (56) + three paints (108) + background path (92)
INK_RECORD = {'picker': 256, 'q': 440}
# The X-T3 5.11 templates: the MONOCHROME picker 36x36, Q 80x48 and list badge 150x42. They have
# the X70's container layout, so build_blob() takes them unchanged.
XT3_TEMPLATES = {'picker': 0xff000868, 'q': 0xff0007b7, 'badge': 0xff000867}
XT3_INK_RECORD = {'picker': 256, 'q': 440, 'badge': 256}
# The badge cell is the picker artwork refitted into the stock badge's canister box (X-T3
# MONOCHROME badge ink: x 1..58, y 2..40 of 150x42): ink rows 3..39, centered on the box.
BADGE_BOX = (1, 58)
BADGE_ROWS = (3, 39)
RED, BLACK = 0, 1       # paint indices: outline key, ink key
EVEN_ODD = 0x1900
OUTLINE = 0.75
SIMPLIFY = 0.04         # units; well below one LCD pixel
POINT = 64              # int16 point units per overlay unit
SCALE_ONE = 4096        # Q scale units
FIXED = 1 << 18         # coordinate units after scaling: POINT * SCALE_ONE
ALIGN = 8


def _polygons(geometry):
    if geometry.is_empty:
        return []
    if geometry.geom_type == 'Polygon':
        return [geometry]
    found = []
    for part in getattr(geometry, 'geoms', []):
        found += _polygons(part)
    return found


def _quantize(value):
    return int(round(value * POINT))


def shape(set_key, slug):
    """[path: [ring: [(x, y) int16 points]]] of the picker artwork, and the
    (scale, dx, dy) integers that refit it into the Q cell."""
    from shapely import union_all
    layers = icon_sets.layers(set_key, GEOMETRY_SLUG.get(slug, slug))
    paths = []
    for paint, geometry in layers:
        if paint != 'ink':
            raise ValueError(f'{set_key}/{slug}: fixed-colour layers are not supported')
        rings = []
        for polygon in _polygons(geometry.simplify(SIMPLIFY)):
            for ring in [polygon.exterior, *polygon.interiors]:
                points = []
                for x, y in list(ring.coords)[:-1]:
                    point = (_quantize(x), _quantize(y))
                    if not points or points[-1] != point:
                        points.append(point)
                while len(points) > 1 and points[0] == points[-1]:
                    points.pop()
                if len(points) >= 3:
                    if len(points) > 255:
                        raise ValueError(f'{set_key}/{slug}: ring of {len(points)} points')
                    rings.append(points)
        if rings:
            paths.append(rings)
    if not paths or len(paths) > 255 or any(len(rings) > 255 for rings in paths):
        raise ValueError(f'{set_key}/{slug}: unexpected path count')
    # icon_sets.q_layers: ink rows 4..44, centred in 80 units.
    x0, y0, x1, y1 = union_all([g for _, g in layers]).bounds
    s = 40 / (y1 - y0)
    dx = (icon_sets.Q_CELL[0] - (x1 - x0) * s) / 2 - x0 * s
    dy = 4 - y0 * s
    return paths, (int(round(s * SCALE_ONE)), int(round(dx * FIXED)), int(round(dy * FIXED)))


def badge_transform(set_key, slug):
    """(scale, dx, dy) integers that refit the picker artwork into the badge cell's canister box."""
    from shapely import union_all
    layers = icon_sets.layers(set_key, GEOMETRY_SLUG.get(slug, slug))
    x0, y0, x1, y1 = union_all([g for _, g in layers]).bounds
    top, bottom = BADGE_ROWS
    s = (bottom - top) / (y1 - y0)
    dx = (BADGE_BOX[0] + BADGE_BOX[1] - (x1 - x0) * s) / 2 - x0 * s
    dy = top - y0 * s
    return int(round(s * SCALE_ONE)), int(round(dx * FIXED)), int(round(dy * FIXED))


def _f32(value):
    return struct.pack('<f', value)


def coordinate(point, scale, offset):
    """One GVFF float, as the camera computes it: int32 then one rounding."""
    return float(point * scale + offset) / FIXED


def path_bytes(rings):
    segments = sum(len(ring) + 1 for ring in rings)
    return 52 + segments + 4 - segments % 4 + 8 * sum(len(ring) for ring in rings)


def blob_size(paths):
    return PREFIX + sum(path_bytes(rings) for rings in paths)


def aligned(size):
    return -(-size // ALIGN) * ALIGN


def build_blob(template, style, paths, transform, ink_record=INK_RECORD):
    """GVFF bytes for one icon from the stock template blob (reference). `transform` is the Q
    or badge refit; the picker style ignores it. `ink_record` is the target's INK_RECORD."""
    scale, dx, dy = (SCALE_ONE, 0, 0) if style == 'picker' else transform
    header = bytearray(template[:PREFIX])
    struct.pack_into('<I', header, 0x14, 1 + len(paths))
    record = list(struct.unpack_from('<13I', template, ink_record[style]))
    record[0], record[3], record[4], record[6] = 3, RED, BLACK, EVEN_ODD
    record[9] = struct.unpack('<I', _f32(OUTLINE))[0]
    out = bytearray(header)
    for rings in paths:
        segments = bytearray()
        coordinates = bytearray()
        for ring in rings:
            segments += bytes([2] + [4] * (len(ring) - 1) + [0])
            for x, y in ring:
                coordinates += _f32(coordinate(x, scale, dx))
                coordinates += _f32(-coordinate(y, scale, dy))
        record[11], record[12] = len(segments), len(coordinates)
        out += struct.pack('<13I', *record) + segments + bytes(4 - len(segments) % 4) + coordinates
    if len(out) != blob_size(paths):
        raise ValueError('GVFF size mismatch')
    return bytes(out)


def packs():
    """[(name, set, label, [(slug, paths, transform)])] for every pack."""
    return [(name, key, label, [(slug, *shape(key, slug)) for slug in SLUGS])
            for name, key, label in PACKS]


def _numbers(values, per_line=16):
    values = list(values)
    lines = [', '.join(str(v) for v in values[i:i + per_line]) for i in range(0, len(values), per_line)]
    return '{\n    ' + ',\n    '.join(lines) + ',\n}' if values else '{0}'


def render_c(data):
    c = ['/* Generated by decomp/mods/lib/films/film_icon_packs.py from icon_sets.py. Do not edit. */',
         '#include "film_icon_packs.h"', '']
    letters = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ'
    glyph_bytes = []
    glyph_offsets = []
    for letter in letters:
        glyph_offsets.append(len(glyph_bytes))
        geometry = icon_sets.text(letter, 2, 3, 6, 1.4)
        x0, y0, x1, y1 = geometry.bounds
        from shapely import affinity
        geometry = affinity.translate(affinity.scale(geometry, xfact=4 / (x1 - x0), yfact=6 / (y1 - y0), origin=(x0, y0)), -x0 * 4 / (x1 - x0), -y0 * 6 / (y1 - y0))
        polygons = _polygons(geometry)
        rings = [ring for polygon in polygons for ring in (polygon.exterior, *polygon.interiors)]
        glyph_bytes.append(len(rings))
        for ring in rings:
            points = list(ring.coords)[:-1]
            glyph_bytes.append(len(points))
            for x, y in points:
                glyph_bytes.extend((round(x * 16), round(y * 16)))
    glyph_offsets.append(len(glyph_bytes))
    c.append('/* A-Z monogram filled contours, 1/16 film-cell units. */')
    c.append(f'const unsigned short film_monogram_offsets[27] = {_numbers(glyph_offsets, 16)};')
    c.append(f'const unsigned char film_monogram_data[] = {_numbers(glyph_bytes, 24)};')
    c.append('')
    tables = []
    for name, key, label, icons in data:
        shapes, points, entries, total = [], [], [], 0
        for slug, paths, (scale, dx, dy) in icons:
            entry = dict(shape=len(shapes), point=len(points) // 2, scale=scale, dx=dx, dy=dy,
                         picker=blob_size(paths), q=blob_size(paths), slug=slug)
            shapes.append(len(paths))
            for rings in paths:
                shapes.append(len(rings))
                shapes += [len(ring) for ring in rings]
                for ring in rings:
                    for x, y in ring:
                        points += [x, y]
            total += aligned(entry['picker']) + aligned(entry['q'])
            entries.append(entry)
        if max(abs(v) for v in points) > 0x7fff:
            raise ValueError('point outside int16')
        c.append(f'/* {label}: review set {key.upper()}, {len(points) // 2} points, '
                 f'{total} bytes of GVFF when built. */')
        c.append(f'static const unsigned char {name}_shapes[] = {_numbers(shapes, 24)};')
        c.append(f'static const short {name}_points[] = {_numbers(points, 12)};')
        tables.append((name, entries, total))
    c.append('')
    c.append('const struct film_icon_pack film_icon_packs[FILM_ICON_PACKS] = {')
    for name, entries, total in tables:
        c.append(f'    {{{name}_shapes, {name}_points, {total}u, {{')
        for e in entries:
            c.append(f'        {{{e["shape"]}u, {e["point"]}u, {e["scale"]}, {e["dx"]}, {e["dy"]}}}, /* {e["slug"]} */')
        c.append('    }},')
    c.append('};')
    return '\n'.join(c) + '\n'


def render_header():
    return '\n'.join([
        '/* Generated by decomp/mods/lib/films/film_icon_packs.py. Do not edit. */',
        f'#define FILM_ICON_PACK_POINT {POINT}',
        f'#define FILM_ICON_PACKS {len(PACKS)}',
        f'#define FILM_ICON_PACK_SLUGS {len(SLUGS)}',
        f'#define FILM_ICON_PACK_TEMPLATE_PICKER {TEMPLATES["picker"]:#x}u',
        f'#define FILM_ICON_PACK_TEMPLATE_Q {TEMPLATES["q"]:#x}u',
        f'#define FILM_ICON_PACK_PREFIX {PREFIX}u',
        f'#define FILM_ICON_PACK_INK_RECORD_PICKER {INK_RECORD["picker"]}u',
        f'#define FILM_ICON_PACK_INK_RECORD_Q {INK_RECORD["q"]}u',
        f'#define FILM_ICON_PACK_SCALE_ONE {SCALE_ONE}',
        f'#define FILM_ICON_PACK_FIXED_SHIFT {FIXED.bit_length() - 1}',
        f'#define FILM_ICON_PACK_ALIGN {ALIGN}u',
        f'#define FILM_ICON_PACK_SLUG_CLASSIC_CHROME {SLUGS.index("classic-chrome")}u',
        f'#define FILM_ICON_PACK_SLUG_LEICA_X {SLUGS.index("leica-x")}u',
        '/* Slugs, in film_icon_pack_ids order (lib/films generate.py emits the ids):',
        ' * ' + ' '.join(SLUGS) + ' */',
        '']) + '\n'


HEADER = HERE / 'icon-packs' / 'include' / 'film_icon_packs.generated.h'


def check_templates(firmware, templates=TEMPLATES, ink_record=INK_RECORD, entries=None):
    """The stock template layout the camera builder assumes. `templates` and `ink_record` are
    the target's (XT3_TEMPLATES, XT3_INK_RECORD for the X-T3); `entries` is its resource catalog
    when it is not the X70's."""
    from tools.gvff import GVFF, catalog
    entries = catalog(firmware) if entries is None else entries
    blobs = {}
    for style, key in templates.items():
        blob = entries[key].read(firmware)
        vector = GVFF.parse(blob)
        if (len(vector.paints) != 3 or vector.ramps or vector.tail or
                vector.paints[RED].parameters[:4] != (1.0, 0.0, 0.0, 1.0) or
                vector.paints[BLACK].parameters[:4] != (0.0, 0.0, 0.0, 1.0) or
                vector.paths[0].segments != bytes([2, 4, 4, 4, 0]) or vector.paths[1].offset != PREFIX):
            raise ValueError(f'{key:#x}: unexpected template layout')
        ink = max(vector.paths[1:], key=lambda p: len(p.segments))
        if ink.offset != ink_record[style] or ink.words[5] != 0x29a:
            raise ValueError(f'{key:#x}: unexpected ink record')
        blobs[style] = blob
    return blobs


def preview(out, data):
    """Camera-format blobs (from the ELF's templates) and a check sheet."""
    from tools import gvff
    from tools.film_sim_recipes import DEFAULT_ELF, Firmware
    from PIL import Image, ImageDraw
    templates = check_templates(Firmware(DEFAULT_ELF))
    out.mkdir(parents=True, exist_ok=True)
    for name, _, label, icons in data:
        cells = []
        for slug, paths, transform in icons:
            for style in ('picker', 'q'):
                blob = build_blob(templates[style], style, paths, transform)
                vector = gvff.GVFF.parse(blob)
                if vector.serialize() != blob:
                    raise ValueError('GVFF does not round-trip')
                (out / f'{name}-{slug}-{style}.gvff').write_bytes(blob)
                png = out / f'{name}-{slug}-{style}.png'
                gvff.render(vector, png, scale=4, background=(40, 40, 40, 255))
                cells.append((f'{slug} {style}', Image.open(png).convert('RGB')))
        width = max(c.width for _, c in cells) + 8
        height = max(c.height for _, c in cells) + 22
        sheet = Image.new('RGB', (8 * width, -(-len(cells) // 8) * height), (70, 70, 74))
        draw = ImageDraw.Draw(sheet)
        for k, (text, cell) in enumerate(cells):
            x, y = (k % 8) * width, (k // 8) * height
            sheet.paste(cell, (x + 4, y + 18))
            draw.text((x + 4, y + 3), text, fill='white')
        sheet.save(out / f'{name}-check.png')
        print(label, len(icons) * 2, 'blobs')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--check', action='store_true', help='fail if the generated files are stale')
    parser.add_argument('--preview', type=Path, help='write GVFF blobs and check sheets here')
    args = parser.parse_args()
    data = packs()
    if args.preview:
        preview(args.preview, data)
        return
    outputs = {OUTPUT: render_c(data), HEADER: render_header()}
    stale = [path for path, text in outputs.items() if not path.exists() or path.read_text() != text]
    if args.check:
        if stale:
            sys.exit('stale: ' + ', '.join(str(p.relative_to(ROOT)) for p in stale))
        return
    for path in stale:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(outputs[path])
        print('wrote', path.relative_to(ROOT))


if __name__ == '__main__':
    main()
