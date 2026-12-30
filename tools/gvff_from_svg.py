"""Compile our own SVG artwork into palette-ink GVFF vectors.

The source is an SVG whose root has `viewBox="0 0 W H"` (top-left origin,
y down) and only filled `<path>` children. The vector is W by H units, or the
root's `width` and `height` when given, with the viewBox scaled to fill them:
a setting icon is drawn on its LCD pixel grid, `viewBox="0 0 45 30"`, and
compiled to `width="40" height="30"` overlay units (the LCD stretches x by
9/8). Each path becomes
one GVFF path record painted with the palette ink, so themes, selection and
the disabled state color it like stock artwork. Paths keep their curves:
lines stay lines; cubic, quadratic and arc commands become OpenVG cubics.
`fill-rule="evenodd"` cuts holes (the stock plate knockouts); any other path
fills nonzero. Strokes are refused: outline them in the editor first.

    .venv/bin/python -m tools.gvff_from_svg ICON.svg --preview OUT.png
"""
import math
from pathlib import Path
import re
import struct
import xml.etree.ElementTree as ET

from tools.gvff import GVFF, Paint, PathRecord

MOVE, LINE, CUBIC, CLOSE = 2, 4, 12, 0
EVEN_ODD, NON_ZERO = 0x1900, 0x1901
INKS = {'currentcolor', 'black', '#000', '#000000', 'white', '#fff', '#ffffff'}
PATH_ATTRIBUTES = {'d', 'fill', 'fill-rule', 'id'}
TOKEN = re.compile(r'[MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?')
ARITY = {'M': 2, 'L': 2, 'H': 1, 'V': 1, 'C': 6, 'S': 4, 'Q': 4, 'T': 2, 'A': 7, 'Z': 0}


class SvgError(ValueError):
    pass


def _word(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def _tokens(data):
    tokens = TOKEN.findall(data)
    if TOKEN.sub('', data).replace(',', '').strip():
        raise SvgError(f'unsupported path syntax: {TOKEN.sub("", data).strip()!r}')
    return tokens


def _arc_cubics(start, rx, ry, angle, large, sweep, end):
    """SVG endpoint arc as cubic control triples (SVG 1.1 appendix F.6)."""
    (x1, y1), (x2, y2) = start, end
    if (x1, y1) == (x2, y2):
        return []
    rx, ry = abs(rx), abs(ry)
    if rx == 0 or ry == 0:
        return [((x1, y1), (x2, y2), (x2, y2))]
    phi = math.radians(angle)
    cos, sin = math.cos(phi), math.sin(phi)
    dx, dy = (x1 - x2) / 2, (y1 - y2) / 2
    px, py = cos * dx + sin * dy, -sin * dx + cos * dy
    scale = px * px / (rx * rx) + py * py / (ry * ry)
    if scale > 1:
        rx, ry = rx * math.sqrt(scale), ry * math.sqrt(scale)
    numerator = rx * rx * ry * ry - rx * rx * py * py - ry * ry * px * px
    factor = math.sqrt(max(0.0, numerator / (rx * rx * py * py + ry * ry * px * px)))
    if large == sweep:
        factor = -factor
    cxp, cyp = factor * rx * py / ry, -factor * ry * px / rx
    cx = cos * cxp - sin * cyp + (x1 + x2) / 2
    cy = sin * cxp + cos * cyp + (y1 + y2) / 2

    def heading(ux, uy):
        return math.atan2(uy, ux)
    theta = heading((px - cxp) / rx, (py - cyp) / ry)
    delta = heading((-px - cxp) / rx, (-py - cyp) / ry) - theta
    if sweep and delta < 0:
        delta += 2 * math.pi
    elif not sweep and delta > 0:
        delta -= 2 * math.pi
    count = max(1, math.ceil(abs(delta) / (math.pi / 2) - 1e-9))
    step = delta / count
    k = 4 / 3 * math.tan(step / 4)

    def point(t):
        x, y = rx * math.cos(t), ry * math.sin(t)
        return cx + cos * x - sin * y, cy + sin * x + cos * y

    def tangent(t):
        x, y = -rx * math.sin(t), ry * math.cos(t)
        return cos * x - sin * y, sin * x + cos * y
    cubics = []
    for index in range(count):
        a, b = theta + index * step, theta + (index + 1) * step
        p0, p3 = point(a), point(b)
        t0, t3 = tangent(a), tangent(b)
        cubics.append(((p0[0] + k * t0[0], p0[1] + k * t0[1]),
                       (p3[0] - k * t3[0], p3[1] - k * t3[1]), p3))
    cubics[-1] = (cubics[-1][0], cubics[-1][1], (x2, y2))
    return cubics


def path_segments(data):
    """SVG path data as absolute (segment, points) pairs: MOVE/LINE one point,
    CUBIC three, CLOSE none."""
    tokens = _tokens(data)
    out, index, command = [], 0, None
    current = start = (0.0, 0.0)
    control = None          # last cubic/quadratic control for S/T reflection
    previous = ''
    while index < len(tokens):
        if tokens[index].isalpha():
            command = tokens[index]
            index += 1
        elif command is None:
            raise SvgError('path data must start with a command')
        upper, relative = command.upper(), command.islower()
        count = ARITY[upper]
        raw = tokens[index:index + count]
        if len(raw) != count or any(v.isalpha() for v in raw):
            raise SvgError(f'{command} needs {count} numbers')
        values = [float(v) for v in raw]
        index += count
        ox, oy = current if relative else (0.0, 0.0)
        if upper == 'Z':
            out.append((CLOSE, ()))
            current, control = start, None
        elif upper == 'M':
            current = start = (values[0] + ox, values[1] + oy)
            out.append((MOVE, (current,)))
            command = 'l' if relative else 'L'      # extra pairs are lines
            control = None
        elif upper in 'LHV':
            x, y = current
            if upper == 'L':
                x, y = values[0] + ox, values[1] + oy
            elif upper == 'H':
                x = values[0] + (current[0] if relative else 0.0)
            else:
                y = values[0] + (current[1] if relative else 0.0)
            current = (x, y)
            out.append((LINE, (current,)))
            control = None
        elif upper in 'CS':
            if upper == 'C':
                c1 = (values[0] + ox, values[1] + oy)
                rest = values[2:]
            else:
                c1 = ((2 * current[0] - control[0], 2 * current[1] - control[1])
                      if previous in 'CS' and control else current)
                rest = values
            c2 = (rest[0] + ox, rest[1] + oy)
            end = (rest[2] + ox, rest[3] + oy)
            out.append((CUBIC, (c1, c2, end)))
            current, control = end, c2
        elif upper in 'QT':
            if upper == 'Q':
                q = (values[0] + ox, values[1] + oy)
                end = (values[2] + ox, values[3] + oy)
            else:
                q = ((2 * current[0] - control[0], 2 * current[1] - control[1])
                     if previous in 'QT' and control else current)
                end = (values[0] + ox, values[1] + oy)
            c1 = (current[0] + 2 / 3 * (q[0] - current[0]), current[1] + 2 / 3 * (q[1] - current[1]))
            c2 = (end[0] + 2 / 3 * (q[0] - end[0]), end[1] + 2 / 3 * (q[1] - end[1]))
            out.append((CUBIC, (c1, c2, end)))
            current, control = end, q
        else:
            rx, ry, angle, large, sweep, x, y = values
            if large not in (0, 1) or sweep not in (0, 1):
                raise SvgError('arc flags must be 0 or 1')
            end = (x + ox, y + oy)
            out += [(CUBIC, cubic) for cubic in _arc_cubics(current, rx, ry, angle, int(large), int(sweep), end)]
            current, control = end, None
        previous = upper
    if out and out[0][0] != MOVE:
        raise SvgError('path data must start with a move')
    return out


def compile_svg(source):
    """GVFF for an SVG file path or SVG text."""
    text = Path(source).read_text() if isinstance(source, Path) else source
    root = ET.fromstring(text)
    name = lambda element: element.tag.rsplit('}', 1)[-1]
    if name(root) != 'svg':
        raise SvgError('root element must be svg')
    box = root.get('viewBox', '').replace(',', ' ').split()
    try:
        box = [float(v) for v in box]
    except ValueError:
        box = []
    if len(box) != 4 or box[:2] != [0.0, 0.0] or not all(0 < v <= 65535 for v in box[2:]):
        raise SvgError('viewBox must be "0 0 W H" with positive W and H')
    size = [root.get('width', box[2]), root.get('height', box[3])]
    try:
        size = [float(v) for v in size]
    except ValueError:
        raise SvgError('width and height are plain numbers of units') from None
    if not all(v.is_integer() and 0 < v <= 65535 for v in size):
        raise SvgError('the vector size (width and height, else the viewBox) must be positive integers')
    width, height = (int(v) for v in size)
    sx, sy = width / box[2], height / box[3]
    records = []
    for element in root:
        if name(element) in ('title', 'desc'):
            continue
        if name(element) != 'path' or len(element):
            raise SvgError(f'only path elements are supported, not {name(element)}')
        extra = set(element.attrib) - PATH_ATTRIBUTES
        if extra:
            raise SvgError(f'unsupported path attributes {sorted(extra)} (outline strokes; no transforms)')
        if element.get('fill', 'black').lower() not in INKS:
            raise SvgError('paths are one palette ink: fill black, white or currentColor')
        rule = element.get('fill-rule', 'nonzero')
        if rule not in ('nonzero', 'evenodd'):
            raise SvgError('fill-rule must be nonzero or evenodd')
        segments, coordinates = [], []
        for segment, points in path_segments(element.get('d', '')):
            for x, y in points:
                if not (-1e-6 <= x <= box[2] + 1e-6 and -1e-6 <= y <= box[3] + 1e-6):
                    raise SvgError(f'point ({x:g}, {y:g}) is outside the viewBox')
                coordinates += [x * sx, height - y * sy]     # GVFF is y-up
            segments.append(segment)
        if not segments:
            raise SvgError('empty path')
        records.append(PathRecord(
            [2, 0, 1, 0, 0, 0x29a, EVEN_ODD if rule == 'evenodd' else NON_ZERO,
             0x1800, 0x1700, _word(1.0), _word(10), 0, 0],
            b'', b'', b'', 0).with_geometry(bytes(segments), coordinates))
    if not records:
        raise SvgError('no drawable paths')
    paints = [Paint([0, 0x1b00, 0, 0, 0, _word(1), 0, 0, 0])]
    header = struct.pack('<10I4f', 0x46465647, 0, 0x10002, 0, 56,
                         len(records), len(paints), 0, 0x29a, 0, 0, height, width, 0)
    return GVFF(header, [], paints, records)


# Stock role icons (film, metering) key three palette entries: 0 outline,
# 1 ink, 2 plate. The renderer recolors each key for the icon's place.
OUTLINE_KEY, INK_KEY, PLATE_KEY = 0, 1, 2
KEYED_OUTLINE_WIDTH = 0.75


def _key_paint(r, g, b):
    return Paint([0, 0x1b00, _word(r), _word(g), _word(b), _word(1.0), 0, 0xbad00000, 0])


KEYED_PAINTS = [_key_paint(1, 0, 0), _key_paint(0, 0, 0), _key_paint(1, 1, 1)]


def keyed_icon(vector):
    """Stock role-icon GVFF of a compiled two-path SVG: `plate` (the tile behind
    the icon, plate key) then the subject (ink key, stroked with the outline key)."""
    from dataclasses import replace
    if len(vector.paths) != 2:
        raise SvgError('a keyed icon has a plate path and a subject path')
    plate, subject = vector.paths
    words = list(plate.words)
    words[0], words[3], words[4] = 2, OUTLINE_KEY, PLATE_KEY
    plate = replace(plate, words=words)
    words = list(subject.words)
    words[0], words[3], words[4] = 3, OUTLINE_KEY, INK_KEY
    words[7], words[8], words[9] = 0x1801, 0x1701, _word(KEYED_OUTLINE_WIDTH)
    subject = replace(subject, words=words)
    header = bytearray(vector.header)
    struct.pack_into('<I', header, 24, len(KEYED_PAINTS))
    blob = GVFF(bytes(header), [], KEYED_PAINTS, [plate, subject]).serialize()
    if GVFF.parse(blob).serialize() != blob:
        raise SvgError('keyed icon does not round-trip')
    return GVFF.parse(blob)


def pixels(vector):
    """Coverage on the LCD pixel grid (one unit across is 9/8 px): an L image."""
    from PIL import Image
    from tools.gvff import render
    width, height = vector.size
    mask = render(vector, scale=16, background=(0, 0, 0, 0)).getchannel('A')
    return mask.resize((round(width * 9 / 8), round(height)), Image.BOX)


def stock_glyph(code):
    """An X70 icon-font glyph at row-icon height (30 px), cropped to its ink.

    The host font raster is 1-bit, so the glyph is drawn at the largest multiple
    of the size its em limit allows and box-filtered down to antialiased coverage."""
    from PIL import Image
    from tools import fdl
    font = fdl.FDL.from_firmware()
    for supersample in (3, 2, 1):
        try:
            image = fdl.render(font, code, size=(48 * supersample, 30 * supersample))
            break
        except ValueError:
            continue
    image = image.resize((image.width // supersample, image.height // supersample), Image.BOX)
    box = image.getbbox()
    return image.crop((box[0], 0, box[2], 30)) if box else image


def preview(vector, output, stock=(), zoom=8):
    """Actual LCD pixels at `zoom`x (nearest), white on dark and black on white,
    beside stock icon-font glyphs at the same size."""
    from PIL import Image
    tiles = []
    for mask in (pixels(vector), *(stock_glyph(code) for code in stock)):
        size = (mask.width * zoom, mask.height * zoom)
        mask = mask.resize(size, Image.NEAREST)
        for ink, paper in (((255, 255, 255), (38, 38, 38)), ((0, 0, 0), (255, 255, 255))):
            tile = Image.new('RGB', (size[0] + 2 * zoom, size[1] + 2 * zoom), paper)
            tile.paste(Image.new('RGB', size, ink), (zoom, zoom), mask)
            tiles.append(tile)
    sheet = Image.new('RGB', (sum(t.width + 8 for t in tiles), max(t.height for t in tiles)), (128, 128, 128))
    x = 0
    for tile in tiles:
        sheet.paste(tile, (x, 0))
        x += tile.width + 8
    sheet.save(output)


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('svg', type=Path)
    parser.add_argument('--preview', type=Path, required=True, help='PNG: actual LCD pixels at 8x, both palettes')
    parser.add_argument('--stock', default='', help='comma-separated X70 icon-font code points to show beside it (F0CD,F19C)')
    args = parser.parse_args()
    preview(compile_svg(args.svg), args.preview, [int(code, 16) for code in args.stock.split(',') if code])


def svg_from_gvff(vector):
    """SVG text for a filled one-ink GVFF, on the LCD grid compile_svg reads (one unit across is 9/8)."""
    from tools.gvff import COORD_COUNTS
    width, height = (int(v) for v in vector.size)
    paths = []
    for record in vector.paths:
        if not record.flags & 2:
            continue
        rule = 'evenodd' if record.words[6] == EVEN_ODD else 'nonzero'
        values, data = iter(record.coordinates), []
        for segment in record.segments:
            if segment == CLOSE:
                data.append('Z')
                continue
            points = [(next(values) * 9 / 8, height - next(values)) for _ in range(COORD_COUNTS[segment] // 2)]
            data.append({MOVE: 'M', LINE: 'L', CUBIC: 'C'}[segment] + ' '.join(f'{x:.3f} {y:.3f}' for x, y in points))
        paths.append(f'<path fill-rule="{rule}" d="{"".join(data)}"/>')
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
            f'viewBox="0 0 {width * 9 / 8:g} {height}">' + ''.join(paths) + '</svg>\n')
