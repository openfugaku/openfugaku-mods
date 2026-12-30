"""Read X-M5 stock artwork from the selected firmware and reshape its GVFF paths.

Asset generators that draw new pictures from stock ones use it. Every byte
comes from the selected firmware's mapped units; nothing derived from firmware
is checked in. Section 3 (stream-02b602bc, loaded from flash at 0x681000) is
not a stock unit; it holds the icon templates and is hash-checked against
firmware.json.
"""
from hashlib import sha256
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[4]
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError  # noqa: E402
from tools import firmware_registry as registry  # noqa: E402
from tools import gvff  # noqa: E402

SECTION3 = ('stream-02b602bc', 0x681000)
ICO_TABLE = 0x0068d6a8          # X-M5 1.30: 16-byte entries, index id - 0xff000000, pointer at +8


class Stock:
    def __init__(self, firmware_id):
        self.entry = registry.load(firmware_id)
        self.inputs = {}
        self.spans = []
        for unit in ('main',):
            for section in registry.mapped_manifest(self.entry, unit)['sections']:
                self.spans.append((section['address'], self._file(section['file'], section['sha256'])))
        name, base = SECTION3
        stream = next(s for s in self.entry['unpack']['streams'] if s['name'] == name)
        mapped = registry.unit_path(self.entry, 'mapped') / f'{name}.bin'
        self.spans.append((base, self._file(mapped.relative_to(ROOT), stream['sha256'])))
        firmware_json = self.entry['_dir'] / 'firmware.json'
        self.inputs[str(firmware_json.relative_to(ROOT))] = sha256(firmware_json.read_bytes()).hexdigest()

    def _file(self, relative, digest):
        try:
            data = (ROOT / relative).read_bytes()
        except FileNotFoundError:
            raise StockInputError(f'stock input unavailable: {relative}') from None
        if sha256(data).hexdigest() != digest:
            raise StockInputError(f'stock input differs from the registry: {relative}')
        self.inputs[str(relative)] = digest
        return data

    def read(self, address, size):
        for base, data in self.spans:
            if base <= address and address + size <= base + len(data):
                return data[address - base:address - base + size]
        raise StockInputError(f'unmapped stock input {address:#x}+{size:#x}')

    def u64(self, address):
        return struct.unpack('<Q', self.read(address, 8))[0]

    def icon(self, iid):
        pointer = self.u64(ICO_TABLE + (iid - 0xff000000) * 16 + 8)
        for base, data in self.spans:
            if base <= pointer < base + len(data):
                g = gvff.GVFF.parse(data[pointer - base:pointer - base + 0x10000])
                g.tail = b''       # every path is NO_DASH: the tail is foreign data
                return g
        raise StockInputError(f'icon {iid:#x} points outside the mapped stock')


# ------------------------------------------------------------------ paths
def split(path):
    out, k, cur = [], 0, None
    c = path.coordinates
    for s in path.segments:
        n = gvff.COORD_COUNTS[s]
        if s == 2:
            cur = [[], []]
            out.append(cur)
        cur[0].append(s)
        cur[1].extend(c[k:k + n])
        k += n
    return [(tuple(a), tuple(b)) for a, b in out]


def bbox(sub):
    xs, ys = sub[1][0::2], sub[1][1::2]
    return min(xs), min(ys), max(xs), max(ys)


def union(*bs):
    return (min(b[0] for b in bs), min(b[1] for b in bs), max(b[2] for b in bs), max(b[3] for b in bs))


def flatten(sub, steps=12):
    segs, c = sub
    k, pts = 0, []
    for s in segs:
        n = gvff.COORD_COUNTS[s]
        a = c[k:k + n]
        k += n
        if s in (2, 4):
            pts.append(a)
        elif s == 12:
            p0, p1, p2, p3 = pts[-1], a[0:2], a[2:4], a[4:6]
            for i in range(1, steps + 1):
                t = i / steps
                pts.append(tuple((1 - t) ** 3 * p0[j] + 3 * (1 - t) ** 2 * t * p1[j]
                                 + 3 * (1 - t) * t * t * p2[j] + t ** 3 * p3[j] for j in (0, 1)))
    return pts


def signed_area(sub):
    pts = flatten(sub)
    return 0.5 * sum(x0 * y1 - x1 * y0 for (x0, y0), (x1, y1) in zip(pts, pts[1:] + pts[:1]))


def mapto(sub, src, dst):
    sx = (dst[2] - dst[0]) / (src[2] - src[0])
    sy = (dst[3] - dst[1]) / (src[3] - src[1])
    c = list(sub[1])
    for i in range(0, len(c), 2):
        c[i] = dst[0] + (c[i] - src[0]) * sx
        c[i + 1] = dst[1] + (c[i + 1] - src[1]) * sy
    return sub[0], tuple(c)


def reverse(sub):
    """The subpath with reversed winding (MOVE/LINE/CUBIC/CLOSE, absolute)."""
    segs, c = sub
    k, pts, items, start = 0, [], [], None
    for s in segs:
        n = gvff.COORD_COUNTS[s]
        a = c[k:k + n]
        k += n
        if s == 2:
            start = a
            pts.append(a)
        elif s == 4:
            items.append(('L', None))
            pts.append(a)
        elif s == 12:
            items.append(('B', a[:4]))
            pts.append(a[4:])
        elif s == 0 and tuple(pts[-1]) != tuple(start):
            items.append(('L', None))
            pts.append(start)
    nseg, nc = [2], list(pts[-1])
    for i in range(len(items) - 1, -1, -1):
        kind, ctl = items[i]
        if kind == 'L':
            nseg.append(4)
            nc += list(pts[i])
        else:
            nseg.append(12)
            nc += list(ctl[2:4]) + list(ctl[0:2]) + list(pts[i])
    if segs[-1] == 0:
        nseg.append(0)
    return tuple(nseg), tuple(nc)


def rebuild(path, subs):
    segs, co = [], []
    for s, c in subs:
        segs += s
        co += c
    return path.with_geometry(segs, co)


def geometry(subs):
    segments, coordinates = [], []
    for s, c in subs:
        segments += s
        coordinates += c
    return segments, coordinates


def move(sub, dx, dy):
    c = list(sub[1])
    for i in range(0, len(c), 2):
        c[i] += dx
        c[i + 1] += dy
    return sub[0], tuple(c)


def serialize(icon):
    """The icon's bytes, 4-byte aligned, checked to parse back to themselves."""
    blob = icon.serialize()
    blob += bytes(-len(blob) % 4)
    again = gvff.GVFF.parse(blob).serialize()
    if again + bytes(-len(again) % 4) != blob:
        raise StockInputError('icon does not round-trip')
    return blob


def emit(name, data, align):
    """Assembly defining the global object `name` with `data`."""
    lines = [f'        .balign {align}', f'        .globl  {name}', f'        .type   {name}, %object',
             f'{name}:']
    for i in range(0, len(data), 16):
        lines.append('        .byte   ' + ','.join(str(b) for b in data[i:i + 16]))
    lines.append(f'        .size   {name}, {len(data)}')
    return lines
