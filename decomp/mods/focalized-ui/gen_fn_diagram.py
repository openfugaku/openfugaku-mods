#!/usr/bin/env python3
"""Generate the FUNCTION (Fn) SETTING body diagram for one target.

The firmware's body (registry model) selects its entry in
fn-diagram/bodies.json: "stock" keeps the firmware's own body art and
marker table, a file name selects our SVG of that body. A body without an
entry shows no diagram, never another body's. In a drawn diagram each Fn row
(the firmware's native_fn_fields, in stock row order) is marked by the bounds
of the SVG path whose id names the control in the body's checked control
catalog, so a mark always sits on its button.
"""
from hashlib import sha256
import json
import math
import struct
from pathlib import Path
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]

from tools import stock_facts
from tools import firmware_registry as registry  # noqa: E402
from tools.gvff import Paint  # noqa: E402
from tools.gvff_from_svg import CLOSE, MOVE, SvgError, compile_svg, path_segments  # noqa: E402
from decomp.mods.lib.packed_artwork.pack import PackError, pack  # noqa: E402
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, run_generator  # noqa: E402

OUTPUT = 'fn_diagram.h'
KIND_OUTPUT = 'fn_diagram_kind.h'  # what the target shows, without the artwork
CANVAS = (473, 408)  # LCD pixels: stock's 420x408-unit body, stretched 9/8
# Drawings hold coordinates of two decimals, in LCD pixels.
DRAWING_UNITS = 100
# Stock's X70 body (FN_BUTTONS, 0xff00038d) has one paint, RGB 155/255 gray,
# which the page draws as is. A drawn body carries the same paint: the SVG
# compiler's black ink would draw black on the page's black background.
BODY_PAINT = 155 / 255


def body_id(firmware_id):
    return registry.load(firmware_id)['model'].lower().replace('-', '')


def control_id(field):
    """A native_fn_fields name as a control id in the body catalog."""
    if field.startswith('selector_'):
        return 'selector.' + field[len('selector_'):]
    return field + '_button'


def catalog_has(controls, ident):
    name, _, direction = ident.partition('.')
    control = controls.get(name)
    if control is None:
        return False
    return not direction or direction in ((control.get('behavior') or {}).get('directions') or {})


def path_bounds(svg_text):
    """{path id: (x, y, width, height)} in viewBox units."""
    bounds = {}
    for element in ET.fromstring(svg_text):
        ident = element.get('id')
        if element.tag.rsplit('}', 1)[-1] != 'path' or not ident:
            continue
        points = [p for _, ps in path_segments(element.get('d', '')) for p in ps]
        xs, ys = [p[0] for p in points], [p[1] for p in points]
        x0, y0 = int(min(xs)), int(min(ys))
        bounds[ident] = (x0, y0, -int(-max(xs)) - x0, -int(-max(ys)) - y0)
    return bounds


def art_right(svg_text):
    """The drawing's right edge in viewBox units, rounded up."""
    return math.ceil(max(p[0] for element in ET.fromstring(svg_text)
                         if element.tag.rsplit('}', 1)[-1] == 'path'
                         for _, ps in path_segments(element.get('d', '')) for p in ps))


def outline(d):
    """The button's face: its first subpath (the outer contour) as a polygon,
    cubics flattened finely."""
    points, last = [], None
    for kind, ps in path_segments(d):
        if kind == CLOSE or (kind == MOVE and points):
            break
        if len(ps) == 3:
            (x0, y0), (x1, y1), (x2, y2), (x3, y3) = last, *ps
            for i in range(1, 33):
                t = i / 32
                u = 1 - t
                points.append((u**3 * x0 + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t**3 * x3,
                               u**3 * y0 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t**3 * y3))
        else:
            points.append(ps[0])
        last = ps[-1]
    return points


def crossings(polygon, y):
    """Sorted x where the polygon's edges cross the horizontal line y."""
    xs = []
    for (ax, ay), (bx, by) in zip(polygon, polygon[1:] + polygon[:1]):
        if (ay <= y < by) or (by <= y < ay):
            xs.append(ax + (y - ay) * (bx - ax) / (by - ay))
    return sorted(xs)


def button_spans(svg_text):
    """{path id: [(x, y, width)]}: one-pixel rows that lie wholly inside the
    button's face, so a filled highlight never leaves the drawn shape. A row
    is the interval common to the shape at its top, middle and bottom."""
    spans = {}
    for element in ET.fromstring(svg_text):
        ident = element.get('id')
        if element.tag.rsplit('}', 1)[-1] != 'path' or not ident:
            continue
        polygon = outline(element.get('d', ''))
        ys = [p[1] for p in polygon]
        rows = []
        for y in range(int(min(ys)), -int(-max(ys))):
            lines = [crossings(polygon, y + offset) for offset in (1e-6, 0.5, 1 - 1e-6)]
            if len({len(line) for line in lines}) != 1:
                continue
            for i in range(0, len(lines[0]) - 1, 2):
                x0 = math.ceil(max(line[i] for line in lines))
                x1 = math.floor(min(line[i + 1] for line in lines))
                if x1 > x0:
                    rows.append((x0, y, x1 - x0))
        spans[ident] = rows
    return spans


def diagram(firmware_id, read):
    """('none'|'stock'|'drawn', svg bytes, [(field, control, bounds)])."""
    body = body_id(firmware_id)
    choice = json.loads(read(HERE / 'fn-diagram/bodies.json')).get(body)
    if choice is None:
        return 'none', None, []
    if choice == 'stock':
        return 'stock', None, []
    catalog_path = ROOT / 'fujimod/catalog/bodies' / body / 'controls.json'
    catalog = json.loads(read(catalog_path))
    if catalog.get('body_id') != body:
        raise StockInputError(f'{firmware_id}: {catalog_path.name} is not the {body} catalog')
    profile = json.loads(read(stock_facts.ledger_file(firmware_id, 'stock-choice-inputs.json')))
    if profile.get('firmware_sha256') != registry.load(firmware_id)['source']['sha256']:
        raise StockInputError(f'{firmware_id}: stock choice inputs identity differs')
    fields = profile.get('native_fn_fields')
    if not isinstance(fields, list) or not fields:
        raise StockInputError(f'{firmware_id}: no native_fn_fields')
    svg = read(HERE / 'fn-diagram' / choice)
    bounds = path_bounds(svg.decode())
    marks = []
    for field in fields:
        ident = control_id(field)
        if not catalog_has(catalog['controls'], ident):
            raise StockInputError(f'{firmware_id}: {field} has no {ident} in the {body} control catalog')
        if ident not in bounds:
            raise StockInputError(f'{firmware_id}: {choice} draws no {ident}')
        marks.append((field, ident, bounds[ident]))
    return 'drawn', svg, marks


def body_painted(vector):
    """The compiled drawing with stock's body paint in place of its one ink."""
    if len(vector.paints) != 1:
        raise StockInputError('fn diagram: the drawing must compile to one paint')
    words = list(vector.paints[0].words)
    words[2:6] = [struct.unpack('<I', struct.pack('<f', v))[0]
                  for v in (BODY_PAINT, BODY_PAINT, BODY_PAINT, 1.0)]
    vector.paints[0] = Paint(words)
    return vector


def packed(vector):
    """The drawing as lib/vectors stores it: every shape, in fewer bytes."""
    width, height = vector.size
    return pack(vector, (width / CANVAS[0] / DRAWING_UNITS, height / CANVAS[1] / DRAWING_UNITS))


def generate(out, firmware_id):
    inputs = {}

    def read(path):
        data = path.read_bytes()
        inputs[str(path.relative_to(ROOT))] = sha256(data).hexdigest()
        return data

    kind, svg, marks = diagram(firmware_id, read)
    lines = [f'/* Generated by gen_fn_diagram.py for {firmware_id}; do not edit. */',
             '#ifndef FOCALIZED_FN_DIAGRAM_H', '#define FOCALIZED_FN_DIAGRAM_H',
             f'#include "{KIND_OUTPUT}"']
    kinds = [lines[0], '#ifndef FOCALIZED_FN_DIAGRAM_KIND_H', '#define FOCALIZED_FN_DIAGRAM_KIND_H',
             f'#define FOCALIZED_FN_DIAGRAM_STOCK {int(kind == "stock")}',
             f'#define FOCALIZED_FN_DIAGRAM_DRAWN {int(kind == "drawn")}', '#endif', '']
    if kind == 'drawn':
        try:
            vector = compile_svg(svg.decode())
        except SvgError as error:
            raise StockInputError(f'{firmware_id}: fn diagram: {error}') from error
        vector = body_painted(vector)
        width, height = (round(v) for v in vector.size)
        try:
            blob = packed(vector)
        except PackError as error:
            raise StockInputError(f'{firmware_id}: fn diagram: {error}') from error
        lines += [
            '#include "x70_bitmaps.h"',
            '#include "fn_setting.h"',
            f'#define FOCALIZED_FN_DIAGRAM_BUTTONS {len(marks)}',
            # Stock's X70 leaders turn 3 px past the body's right edge.
            f'#define FOCALIZED_FN_LEADER_BEND {art_right(svg.decode()) + 3}',
            'static const unsigned char focalized_fn_body_data[] __attribute__((aligned(4))) = {'
            + ','.join(str(b) for b in blob) + '};',
            f'X70_BITMAP_RESOURCE(focalized_fn_body) = {{X70_BITMAP_RESOURCE_MAGIC, {width}, {height}, '
            'focalized_fn_body_data, sizeof focalized_fn_body_data};',
            '/* Each Fn row\'s button on the body, in LCD pixels: its bounds, and the',
            ' * one-pixel rows inside its shape (first span, span count) a highlight fills. */',
            'static const struct { unsigned short x, y, width, height, first, count; } focalized_fn_marks[] = {']
        spans = button_spans(svg.decode())
        first = 0
        rows = []
        for field, ident, (x, y, w, h) in marks:
            lines.append(f'    {{{x}, {y}, {w}, {h}, {first}, {len(spans[ident])}}}, /* {field}: {ident} */')
            rows += spans[ident]
            first += len(spans[ident])
        lines += ['};',
                  'static const struct Focalized_FnSpan focalized_fn_spans[] = {']
        lines += [f'    {{{x}, {y}, {w}}},' for x, y, w in rows]
        lines.append('};')
    lines += ['#endif', '']
    out.mkdir(parents=True, exist_ok=True)
    (out / OUTPUT).write_text('\n'.join(lines))
    (out / KIND_OUTPUT).write_text('\n'.join(kinds))
    return inputs


if __name__ == '__main__':
    run_generator(generate)
