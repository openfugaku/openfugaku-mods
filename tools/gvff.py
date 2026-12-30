#!/usr/bin/env python3
"""Lossless X70 GVFF editor and host OpenVG-style rasterizer (no ARM/USB).

Layout follows vglib_gradient_initialize/draw, 0x00976144/0x00975e60.
All 1497 X70 catalog vectors use absolute CLOSE/MOVE/LINE/CUBIC, solid paints
and no dash table. Header scratch words and unused paint/path words are kept
raw: they often contain exporter heap/string residue, not meaningful state.
Cairo reproduces the vector geometry/state, not the camera's pixel coverage.
"""
from __future__ import annotations

import argparse
import ctypes as C
import ctypes.util
from dataclasses import dataclass, replace
from io import BytesIO
from pathlib import Path
import struct

CATALOG = 0x23BB10
LAST_RECORD = 0x3723CC
LAST_INDEX = 0x6FE
NO_DASH = 0x29A
COORD_COUNTS = {0: 0, 2: 2, 4: 2, 12: 6}


def _words(raw):
    return list(struct.unpack('<' + 'I' * (len(raw) // 4), raw))


def _float(word):
    return struct.unpack('<f', struct.pack('<I', word))[0]


@dataclass
class Paint:
    # +00 unused/raw, +04 VG_PAINT_TYPE, +08 parameters[5], +1c ramp,
    # +20 unused/raw. Colors RGBA, linear x0/y0/x1/y1, radial cx/cy/fx/fy/r.
    words: list[int]

    @property
    def kind(self):
        return self.words[1]

    @property
    def parameters(self):
        return tuple(_float(w) for w in self.words[2:7])

    @property
    def ramp_index(self):
        return self.words[7]


@dataclass
class PathRecord:
    # +00 draw flags (1 stroke, 2 fill), +04 raw, +08 SRC/SRC_OVER,
    # +0c stroke paint, +10 fill paint, +14 dash table index (not transform!),
    # +18 fill rule, +1c join, +20 cap, +24 width, +28 miter float,
    # +2c segment count, +30 coordinate byte count.
    words: list[int]
    segments: bytes
    padding: bytes
    coordinate_data: bytes
    offset: int = 0

    @property
    def coordinates(self):
        return struct.unpack('<' + 'f' * (len(self.coordinate_data) // 4), self.coordinate_data)

    @property
    def flags(self):
        return self.words[0]

    @property
    def stroke_width(self):
        return _float(self.words[9])

    def with_geometry(self, segments, coordinates):
        segments = bytes(segments)
        words = self.words.copy()
        data = struct.pack('<' + 'f' * len(coordinates), *coordinates)
        words[11:13] = [len(segments), len(data)]
        # Stock consumes floor(n/4)*4+4 bytes even for aligned n.
        return replace(self, words=words, segments=segments,
                       padding=bytes(4 - len(segments) % 4), coordinate_data=data)

    def serialize(self):
        expected = sum(COORD_COUNTS[s] for s in self.segments)
        if len(self.coordinate_data) != expected * 4:
            raise ValueError('path coordinate count does not match segments')
        if len(self.padding) != 4 - len(self.segments) % 4:
            raise ValueError('invalid segment padding')
        words = self.words.copy()
        words[11:13] = [len(self.segments), len(self.coordinate_data)]
        return struct.pack('<13I', *words) + self.segments + self.padding + self.coordinate_data


@dataclass
class GVFF:
    # Header +04 raw exporter pointer, +08 version u16 pair, +0c raw,
    # +10 header size, +14 paths, +18 paints, +1c ramps, +20 dash limit/raw
    # (stock exporter leaves heap residue here), +24 raw, +28 float bounds.
    header: bytes
    ramps: list[bytes]
    paints: list[Paint]
    paths: list[PathRecord]
    tail: bytes = b''

    @property
    def bounds(self):
        return struct.unpack_from('<4f', self.header, 0x28)

    @property
    def size(self):
        x0, y0, x1, y1 = self.bounds
        return abs(x1 - x0), abs(y1 - y0)

    @classmethod
    def parse(cls, blob):
        blob = bytes(blob)
        if len(blob) < 56 or blob[:4] != b'GVFF':
            raise ValueError('not a GVFF resource')
        words = _words(blob[:40])
        if words[4] != 56:
            raise ValueError('unsupported GVFF header size')
        cursor = 56

        def take(size):
            nonlocal cursor
            if size < 0 or cursor + size > len(blob):
                raise ValueError(f'truncated GVFF at {cursor:#x}, need {size}')
            raw = blob[cursor:cursor + size]
            cursor += size
            return raw

        ramps = []
        for _ in range(words[7]):
            count_raw = take(4)
            count = struct.unpack('<I', count_raw)[0]
            ramps.append(count_raw + take(count * 20))
        paints = [Paint(_words(take(36))) for _ in range(words[6])]
        paths = []
        for _ in range(words[5]):
            offset = cursor
            record = _words(take(52))
            segments = take(record[11])
            if set(segments) - COORD_COUNTS.keys():
                raise ValueError(f'unsupported OpenVG segments at {offset:#x}')
            padding = take(4 - len(segments) % 4)
            coords = take(record[12])
            path = PathRecord(record, segments, padding, coords, offset)
            path.serialize()  # Validate counts, including close having no coordinates.
            for flag, index in [(1, 3), (2, 4)]:
                if path.flags & flag and record[index] >= len(paints):
                    raise ValueError('paint index out of range')
            paths.append(path)
        return cls(blob[:56], ramps, paints, paths, blob[cursor:])

    def serialize(self):
        header = bytearray(self.header)
        struct.pack_into('<3I', header, 0x14, len(self.paths), len(self.paints), len(self.ramps))
        return (bytes(header) + b''.join(self.ramps) +
                b''.join(struct.pack('<9I', *p.words) for p in self.paints) +
                b''.join(p.serialize() for p in self.paths) + self.tail)

    def describe(self):
        """Decoded fields with opaque words explicitly labeled raw (JSON-safe)."""
        header = _words(self.header[:40])
        return {
            'version': struct.unpack_from('<2H', self.header, 8),
            'header_size': header[4], 'bounds': self.bounds,
            'path_count': len(self.paths), 'paint_count': len(self.paints),
            'ramp_count': len(self.ramps), 'dash_limit_raw': f'{header[8]:08x}',
            'header_raw': {f'{i * 4:02x}': f'{header[i]:08x}' for i in (1, 3, 9)},
            'ramps': [list(struct.iter_unpack('<5f', raw[4:])) for raw in self.ramps],
            'paints': [{'kind': f'{p.kind:04x}', 'parameters': p.parameters,
                        'ramp_index': p.ramp_index,
                        'raw_00': f'{p.words[0]:08x}', 'raw_20': f'{p.words[8]:08x}'}
                       for p in self.paints],
            'paths': [{'offset': p.offset, 'draw_flags': p.flags,
                       'raw_04': f'{p.words[1]:08x}', 'blend_option': p.words[2],
                       'stroke_paint': p.words[3], 'fill_paint': p.words[4],
                       'dash_index': p.words[5], 'fill_rule': f'{p.words[6]:04x}',
                       'join': f'{p.words[7]:04x}', 'cap': f'{p.words[8]:04x}',
                       'stroke_width': p.stroke_width, 'miter_limit': _float(p.words[10]),
                       'segments': list(p.segments), 'padding_raw': p.padding.hex(),
                       'coordinates': p.coordinates} for p in self.paths],
            'tail_raw': self.tail.hex(),
        }

    def dash(self, index):
        if index == NO_DASH or index >= struct.unpack_from('<I', self.header, 0x20)[0]:
            return (), 0.0
        at = index * 32
        if at + 32 > len(self.tail):
            raise ValueError('dash table index out of range')
        count = struct.unpack_from('<I', self.tail, at)[0]
        if count > 6:
            raise ValueError('dash record exceeds eight-word slot')
        phase = struct.unpack_from('<f', self.tail, at + 4)[0]
        return struct.unpack_from('<' + 'f' * count, self.tail, at + 8), phase


@dataclass(frozen=True)
class CatalogEntry:
    key: int
    width: int
    height: int
    kind: int
    pointer: int
    end: int
    raw_descriptor: bytes = b''
    diagnostic: str | None = None

    def read(self, firmware):
        if self.diagnostic is not None:raise ValueError(self.diagnostic)
        return firmware.read(self.pointer, self.end - self.pointer)


def catalog(firmware):
    """Read the split stock catalog; extents include opaque alignment/trailing data."""
    return catalog_from_layout(firmware, dict(table=CATALOG, final_table=LAST_RECORD,
        final_first_index=LAST_INDEX, last_index=LAST_INDEX))


def catalog_from_layout(firmware, layout):
    """Read resource IDs through the selected firmware's checked getter layout."""
    table, final, first, last = (layout[key] for key in
        ('table', 'final_table', 'final_first_index', 'last_index'))
    if (any(type(value) is not int for value in (table, final, first, last))
            or min(table, final) <= 0 or table % 4 or final % 4
            or not 0 < first <= last <= 0x10000):
        raise ValueError('Invalid split resource catalog layout')
    kind_bytes=layout.get('kind_bytes',4)  # Existing X70 layout ABI reads a word.
    if type(kind_bytes) is not int or kind_bytes not in (1,4):
        raise ValueError('Resource kind width must be checked byte or word')
    segments=[]
    for base,length,_ in firmware.segments:
        if type(base) is not int or type(length) is not int or not 0<=base<base+length<=1<<32:
            raise ValueError('Invalid initialized resource segment')
        segments.append((base,base+length))
    ordered=sorted(segments)
    if any(a[1]>b[0] for a,b in zip(ordered,ordered[1:])):
        raise ValueError('Overlapping initialized resource segments')
    def owners(address,size):return [(a,z) for a,z in segments if a<=address<address+size<=z]
    rows=[]
    for i in range(last+1):
        address=table+12*i if i<first else final+12*(i-first)
        if len(owners(address,12))!=1:raise ValueError('Descriptor outside one initialized span')
        raw=firmware.read(address,12)
        if len(raw)!=12:raise ValueError('Truncated descriptor')
        width,height=struct.unpack_from('<HH',raw)
        kind=raw[4] if kind_bytes==1 else struct.unpack_from('<I',raw,4)[0]
        pointer=struct.unpack_from('<I',raw,8)[0]
        rows.append((width,height,kind,pointer,raw))
    tables=((table,table+first*12),(final,final+(last-first+1)*12))
    barriers=sorted({r[3] for r in rows if r[3]} | {v for pair in tables for v in pair})
    result={}
    import bisect
    for i,(width,height,kind,pointer,raw) in enumerate(rows):
        key=0xff000000|i;diagnostic=None;end=pointer
        spans=owners(pointer,1) if pointer else []
        if not pointer:diagnostic='Null resource payload pointer'
        elif len(spans)!=1:diagnostic='Payload pointer outside one initialized span'
        elif any(a<=pointer<z for a,z in tables):diagnostic='Payload pointer overlaps descriptor table'
        else:
            _,limit=spans[0];n=bisect.bisect_right(barriers,pointer)
            end=min(limit,barriers[n]) if n<len(barriers) else limit
            if end<=pointer:diagnostic='Resource payload has no bounded extent'
        result[key]=CatalogEntry(key,width,height,kind,pointer,end,raw,diagnostic)
    return result


class _Cairo:
    """Small ctypes binding, avoids adding a Python rendering dependency."""
    def __init__(self):
        name = ctypes.util.find_library('cairo')
        if not name:
            # uv's standalone Python does not search Homebrew's prefix.
            for prefix in ('/opt/homebrew/lib', '/usr/local/lib'):
                if Path(prefix, 'libcairo.2.dylib').exists():
                    name = str(Path(prefix, 'libcairo.2.dylib'))
                    break
        if not name:
            raise RuntimeError('host rendering requires libcairo (brew install cairo)')
        lib = C.CDLL(name)
        pointer, double, integer = C.c_void_p, C.c_double, C.c_int
        signatures = {
            'image_surface_create': (pointer, [integer, integer, integer]),
            'create': (pointer, [pointer]), 'destroy': (None, [pointer]),
            'set_antialias': (None, [pointer, integer]),
            'surface_destroy': (None, [pointer]), 'status': (integer, [pointer]),
            'translate': (None, [pointer, double, double]),
            'scale': (None, [pointer, double, double]),
            'transform': (None, [pointer, pointer]),
            'set_source_rgba': (None, [pointer] + [double] * 4),
            'set_operator': (None, [pointer, integer]), 'paint': (None, [pointer]),
            'new_path': (None, [pointer]), 'close_path': (None, [pointer]),
            'move_to': (None, [pointer, double, double]),
            'line_to': (None, [pointer, double, double]),
            'curve_to': (None, [pointer] + [double] * 6),
            'set_fill_rule': (None, [pointer, integer]),
            'set_line_cap': (None, [pointer, integer]),
            'set_line_join': (None, [pointer, integer]),
            'set_line_width': (None, [pointer, double]),
            'set_miter_limit': (None, [pointer, double]),
            'set_dash': (None, [pointer, pointer, integer, double]),
            'fill_preserve': (None, [pointer]), 'stroke': (None, [pointer]),
            'set_source': (None, [pointer, pointer]),
            'pattern_create_linear': (pointer, [double] * 4),
            'pattern_create_radial': (pointer, [double] * 6),
            'pattern_add_color_stop_rgba': (None, [pointer] + [double] * 5),
            'pattern_set_extend': (None, [pointer, integer]),
            'pattern_destroy': (None, [pointer]),
        }
        for short, (result, args) in signatures.items():
            fn = getattr(lib, 'cairo_' + short)
            fn.restype, fn.argtypes = result, args
            setattr(self, short, fn)
        self.write_type = C.CFUNCTYPE(integer, pointer, pointer, C.c_uint)
        self.write_png = lib.cairo_surface_write_to_png_stream
        self.write_png.restype = integer
        self.write_png.argtypes = [pointer, self.write_type, pointer]


def render(resource, output=None, *, scale=1, background=(0, 0, 0, 0), transform=None, size=None,
           antialias=True):
    """Return PIL RGBA; OpenVG bounds become a top-left image, y inverted.

    transform is an optional OpenVG column-major 3x3 affine matrix, applied
    after normalization and before paths. Projective transforms fail explicitly.
    Gradient paint/ramp support follows the loader (PAD, premultiplied stops).
    size optionally gives the UI layout's logical viewport (e.g. 30x25 status).
    Pixel antialiasing is Cairo's; final acceptance requires firmware rendering.
    antialias=False samples path coverage at pixel centers without area averaging.
    """
    from PIL import Image
    if not isinstance(resource, GVFF):
        resource = GVFF.parse(resource)
    if scale <= 0:
        raise ValueError('scale must be positive')
    vg = _Cairo()
    width, height = resource.size
    view_width, view_height = size or (width, height)
    if min(width, height, view_width, view_height) <= 0:
        raise ValueError('empty vector bounds or viewport')
    surface = vg.image_surface_create(0, round(view_width * scale), round(view_height * scale))
    ctx = vg.create(surface)
    patterns = []
    try:
        if not antialias:
            vg.set_antialias(ctx, 1)  # CAIRO_ANTIALIAS_NONE
        vg.set_source_rgba(ctx, *background)
        vg.paint(ctx)
        vg.scale(ctx, scale * view_width / width, scale * view_height / height)
        x0, y0, x1, y1 = resource.bounds
        vg.translate(ctx, -min(x0, x1), max(y0, y1))
        vg.scale(ctx, 1, -1)
        if transform is not None:
            if len(transform) != 9 or tuple(transform[i] for i in (2, 5, 8)) != (0, 0, 1):
                raise ValueError('only affine OpenVG transforms are supported')
            matrix = (C.c_double * 6)(*(transform[i] for i in (0, 1, 3, 4, 6, 7)))
            vg.transform(ctx, matrix)
        for paint in resource.paints:
            p = paint.parameters
            if paint.kind == 0x1B00:
                patterns.append(None)
                continue
            if paint.kind == 0x1B01:
                pattern = vg.pattern_create_linear(*p[:4])
            elif paint.kind == 0x1B02:
                pattern = vg.pattern_create_radial(p[2], p[3], 0, p[0], p[1], p[4])
            else:
                raise ValueError(f'unsupported paint {paint.kind:#x}')
            patterns.append(pattern)
            vg.pattern_set_extend(pattern, 3)  # PAD
            raw = resource.ramps[paint.ramp_index]
            for stop in struct.iter_unpack('<5f', raw[4:]):
                vg.pattern_add_color_stop_rgba(pattern, *stop)

        def set_paint(index):
            if patterns[index] is None:
                vg.set_source_rgba(ctx, *resource.paints[index].parameters[:4])
            else:
                vg.set_source(ctx, patterns[index])

        # Match stock state inheritance: rule changes only with fill paint,
        # stroke parameters change with paint, width or dash index.
        previous = None
        for path in resource.paths:
            w = path.words
            vg.set_operator(ctx, 1 if w[2] == 0 else 2)  # SRC / SRC_OVER
            if not path.flags:
                previous = path
                continue
            if path.flags & 2 and (previous is None or not previous.flags & 2 or w[4] != previous.words[4]):
                if w[6] not in (0x1900, 0x1901):
                    raise ValueError('unknown fill rule')
                vg.set_fill_rule(ctx, 1 if w[6] == 0x1900 else 0)
            if path.flags & 1 and (previous is None or not previous.flags & 1 or
                                   any(w[i] != previous.words[i] for i in (3, 5, 9))):
                vg.set_line_width(ctx, path.stroke_width)
                vg.set_line_join(ctx, {0x1800: 0, 0x1801: 1, 0x1802: 2}[w[7]])
                vg.set_line_cap(ctx, {0x1700: 0, 0x1701: 1, 0x1702: 2}[w[8]])
                vg.set_miter_limit(ctx, _float(w[10]))
                dash, phase = resource.dash(w[5])
                array = (C.c_double * len(dash))(*dash)
                vg.set_dash(ctx, array, len(dash), phase)
            vg.new_path(ctx)
            coordinates = iter(path.coordinates)
            for segment in path.segments:
                if segment == 0:
                    vg.close_path(ctx)
                else:
                    values = [next(coordinates) for _ in range(COORD_COUNTS[segment])]
                    {2: vg.move_to, 4: vg.line_to, 12: vg.curve_to}[segment](ctx, *values)
            if path.flags & 2:
                set_paint(w[4])
                vg.fill_preserve(ctx)
            if path.flags & 1:
                set_paint(w[3])
                vg.stroke(ctx)
            previous = path
        if vg.status(ctx):
            raise RuntimeError(f'Cairo render status {vg.status(ctx)}')
        stream = BytesIO()

        @vg.write_type
        def write(_closure, data, size):
            stream.write(C.string_at(data, size))
            return 0

        if vg.write_png(surface, write, None):
            raise RuntimeError('Cairo PNG write failed')
        image = Image.open(BytesIO(stream.getvalue())).convert('RGBA')
        if output:
            output = Path(output)
            output.parent.mkdir(parents=True, exist_ok=True)
            image.save(output)
        return image
    finally:
        for pattern in patterns:
            if pattern:
                vg.pattern_destroy(pattern)
        vg.destroy(ctx)
        vg.surface_destroy(surface)


def pack(blob):
    """GVFF resources in another firmware's unpacked resource stream.

    Newer Fujifilm generations keep the X70 GVFF record format but their own
    catalogs; this splits a stream at each record header. Keys are byte
    offsets into the stream. Bytes between records are kept with the earlier
    record (alignment and catalog data), so only parsable ones are returned.
    """
    import re
    starts = [m.start() for m in re.finditer(b'GVFF', blob)] + [len(blob)]
    found = []
    for start, end in zip(starts, starts[1:]):
        try:
            found.append((start, GVFF.parse(blob[start:end])))
        except ValueError:
            pass
    return found


def sheet_items(resources, scale):
    """(label, image, index row) for contact_sheet; ink is in vector units."""
    from hashlib import sha256
    from tools.contact_sheet import ink_box
    items = []
    for label, key, vector in resources:
        row = dict(key=label, width=0, height=0, ink='', sha256='')
        image = None
        try:
            width, height = vector.size
            row.update(width=round(width), height=round(height),
                       sha256=sha256(vector.serialize()).hexdigest()[:16])
            image = render(vector, scale=scale, background=(1, 1, 1, 1))
            box = ink_box(image)
            if box:
                row['ink'] = ','.join(f'{v/scale:g}' for v in (box[0], box[1], box[2]+1, box[3]+1))
        except Exception as error:  # report, do not hide, unrenderable records
            row['ink'] = 'error: ' + type(error).__name__
        items.append((label, image, row))
    return items


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    one = commands.add_parser('render', help='render one X70 catalog vector')
    one.add_argument('key', type=lambda x: int(x, 16))
    one.add_argument('output', type=Path)
    one.add_argument('--scale', type=int, default=1)
    many = commands.add_parser('sheet', help='labeled contact sheets and index.tsv')
    source = many.add_mutually_exclusive_group(required=True)
    source.add_argument('--x70', action='store_true', help='the X70 1.10 stock catalog (keys 0xff000NNN)')
    source.add_argument('--pack', type=Path, help='an unpacked stream of another firmware (keys: offsets)')
    many.add_argument('--out', type=Path, required=True)
    many.add_argument('--scale', type=int, default=2)
    args = parser.parse_args()
    if args.command == 'sheet':
        from tools.contact_sheet import write
        if args.pack:
            resources = [(f'{offset:x}', offset, vector) for offset, vector in pack(args.pack.read_bytes())]
            title = f'GVFF records in {args.pack}; key = byte offset'
        else:
            from tools.fdl import stock_firmware
            firmware = stock_firmware()
            resources = []
            for key, entry in sorted(catalog(firmware).items()):
                if entry.kind == 1:
                    resources.append((f'{key:08x}', key, GVFF.parse(entry.read(firmware))))
            title = 'X70 1.10 stock vector catalog; key = resource ID for assets.json "stock"'
        pages = write(sheet_items(resources, args.scale), args.out, title=title)
        print(f'{len(resources)} resources, {len(pages)} pages, index {args.out / "index.tsv"}')
        return
    try:
        from .film_sim_recipes import Firmware, DEFAULT_ELF
    except ImportError:
        from tools.film_sim_recipes import Firmware, DEFAULT_ELF
    firmware = Firmware(DEFAULT_ELF)
    entry = catalog(firmware)[args.key]
    if entry.kind != 1:
        parser.error('key is not a vector')
    blob = entry.read(firmware)
    vector = GVFF.parse(blob)
    if vector.serialize() != blob:
        raise ValueError('byte round trip failed')
    render(vector, args.output, scale=args.scale)
    import hashlib
    print(f'{args.key:08x}: {entry.width}x{entry.height}, {len(blob)} bytes, '
          f'sha256={hashlib.sha256(blob).hexdigest()}, round trip exact; {args.output}')


if __name__ == '__main__':
    main()
