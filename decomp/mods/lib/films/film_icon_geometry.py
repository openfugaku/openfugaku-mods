"""Built-in film icons as shared geometry, built into GVFF at boot.

Every icon film_svg compiles has the same container: one header per style
(picker 36x36, Q 80x48), the three keyed paints and two path records (plate,
canister) whose words differ only in their segment and coordinate counts.
Each path is a list of rings (MOVE, LINE..., CLOSE) on a half-unit grid, and
the rings repeat across icons: the plate is one rectangle per style and the
canisters of a family differ only in their lettering. So the region keeps
the container once and, per group of icons, each distinct ring once as point
bytes (two per unit) and every icon's ring lists; film_icon_build()
(film_icon_build.c) writes a group's GVFF bytes into zero-filled storage at
FM_BootSettings. A group is linked only when its subscriber is: the catalog
icons by lib/films, the restyled stock icons by lib/films/icon-packs. build()
is that builder in Python: plan() refuses an icon it does not reproduce byte
for byte.
"""
from __future__ import annotations

import re
import struct

from tools.gvff import GVFF

STYLES = ('picker', 'q')
# A group's own symbol, not one of its tables.
GROUP = re.compile('film_icon_group_[a-z]+')
HEADER_BYTES = 56
PAINTS = 3
PATHS = 2
MOVE, LINE, CLOSE = 2, 4, 0
# Words 0..10 of a path record; 11 and 12 are the segment and coordinate byte counts.
PATH_FIXED_WORDS = 11


def _rings(path):
    """((x2, y2), ...) per ring of a path, in half units."""
    segments, coordinates = bytes(path.segments), path.coordinates
    if path.padding != bytes(len(path.padding)):
        raise ValueError('Film icon path padding is not zero')
    rings, at, cursor = [], 0, 0
    while at < len(segments):
        if segments[at] != MOVE:
            raise ValueError('Film icon ring does not start with MOVE')
        ring = []
        while True:
            x, y = (v * 2 for v in coordinates[cursor:cursor + 2])
            cursor += 2
            if not (x.is_integer() and y.is_integer() and 0 <= x <= 255 and 0 <= y <= 255):
                raise ValueError(f'Film icon point ({x / 2}, {y / 2}) is off the half-unit byte grid')
            ring.append((int(x), int(y)))
            at += 1
            if segments[at] != LINE:
                break
        if segments[at] != CLOSE:
            raise ValueError('Film icon ring does not end with CLOSE')
        at += 1
        if len(ring) > 255:
            raise ValueError('Film icon ring has more than 255 points')
        rings.append(tuple(ring))
    return rings


def plan(groups):
    """Tables for {group name: [(symbol, style, blob)]}.

    Returns dict(headers, paints, path_words, groups) where each group is
    dict(points, rings, lists, icons) and icons are (symbol, style index,
    plate rings, ink rings, list offset, size).
    """
    headers, paints, path_words, planned = {}, None, [None] * PATHS, {}
    for name, icons in groups.items():
        unique, lists, entries = {}, [], []
        for symbol, style, blob in icons:
            gvff = GVFF.parse(blob)
            if gvff.serialize() != bytes(blob) or gvff.ramps or gvff.tail:
                raise ValueError(f'{symbol}: not a plain film icon GVFF')
            if len(gvff.paints) != PAINTS or len(gvff.paths) != PATHS:
                raise ValueError(f'{symbol}: expected {PAINTS} paints and {PATHS} paths')
            if headers.setdefault(style, gvff.header) != gvff.header:
                raise ValueError(f'{symbol}: {style} header differs from the other {style} icons')
            words = tuple(w for paint in gvff.paints for w in paint.words)
            if paints is None:
                paints = words
            elif words != paints:
                raise ValueError(f'{symbol}: paints differ from the other film icons')
            counts, offset = [], len(lists)
            for index, path in enumerate(gvff.paths):
                fixed = tuple(path.words[:PATH_FIXED_WORDS])
                if path_words[index] is None:
                    path_words[index] = fixed
                elif path_words[index] != fixed:
                    raise ValueError(f'{symbol}: path {index} record differs from the other film icons')
                rings = _rings(path)
                counts.append(len(rings))
                lists.extend(unique.setdefault(ring, len(unique)) for ring in rings)
            entries.append((symbol, STYLES.index(style), *counts, offset, len(blob)))
        if len(unique) > 256:
            raise ValueError(f'{name}: more than 256 distinct film icon rings')
        points, rings = [], []
        for ring in unique:
            rings.append(len(points))
            points += [len(ring), *(v for point in ring for v in point)]
        if len(points) > 0xffff or len(lists) > 0xffff:
            raise ValueError(f'{name}: film icon geometry exceeds 16-bit offsets')
        planned[name] = dict(points=points, rings=rings, lists=lists, icons=entries)
    tables = dict(headers=[headers.get(style, bytes(HEADER_BYTES)) for style in STYLES],
                  paints=paints, path_words=path_words, groups=planned)
    for name, icons in groups.items():
        for (symbol, _, blob), icon in zip(icons, planned[name]['icons']):
            if build(tables, planned[name], icon) != bytes(blob):
                raise ValueError(f'{symbol}: shared geometry does not rebuild the icon')
    return tables


def half(value):
    """IEEE single bits of value/2, as film_icon_build.c computes them."""
    return struct.unpack('<I', struct.pack('<f', value / 2))[0]


def build(tables, group, icon):
    """GVFF bytes of one planned icon, as film_icon_build() writes them."""
    _, style, plate, ink, offset, _ = icon
    out = bytearray(tables['headers'][style])
    out += struct.pack(f'<{len(tables["paints"])}I', *tables['paints'])
    points, rings, lists = group['points'], group['rings'], group['lists']
    for path, count in enumerate((plate, ink)):
        chosen = [rings[index] for index in lists[offset:offset + count]]
        offset += count
        total = sum(points[at] for at in chosen)
        segments = total + count
        out += struct.pack(f'<{PATH_FIXED_WORDS}I', *tables['path_words'][path])
        out += struct.pack('<2I', segments, total * 8)
        for at in chosen:
            out += bytes([MOVE] + [LINE] * (points[at] - 1) + [CLOSE])
        out += bytes(4 - segments % 4)
        for at in chosen:
            out += struct.pack(f'<{points[at] * 2}I', *(half(v) for v in points[at + 1:at + 1 + points[at] * 2]))
    return bytes(out)


def linked_icons(symbols, read, pointer_bytes=4):
    """{icon symbol: GVFF bytes} of every icon film_icon_build() writes at boot, from a linked image's own tables.

    `symbols` is {name: address} of the image's data objects and `read(address,
    size)` its initialized bytes, cut short at the end of their section. The
    layouts are film_icon_geometry.h's.
    """
    group_format, plan_format = {4: ('<5I', '<IBBBxHxx'), 8: ('<4QI', '<QBBBxHxx')}[pointer_bytes]
    names = {address: name for name, address in symbols.items()}

    def words(address, code, count):
        data = read(address, struct.calcsize(code) * count)
        if len(data) != struct.calcsize(code) * count:
            raise ValueError(f'Film icon table at {address:#x} is not whole in the image')
        return struct.unpack(f'<{count}{code[-1]}', data)

    headers = read(symbols['film_icon_headers'], HEADER_BYTES * len(STYLES))
    path_words = words(symbols['film_icon_path_words'], '<I', PATH_FIXED_WORDS * PATHS)
    tables = dict(headers=[headers[at:at + HEADER_BYTES] for at in range(0, len(headers), HEADER_BYTES)],
                  paints=words(symbols['film_icon_paints'], '<I', 9 * PAINTS),
                  path_words=[path_words[at:at + PATH_FIXED_WORDS] for at in range(0, len(path_words), PATH_FIXED_WORDS)])
    icons = {}
    for group in filter(GROUP.fullmatch, symbols):
        points, rings, lists, plans, count = struct.unpack(
            group_format, read(symbols[group], struct.calcsize(group_format)))
        planned = []
        for index in range(count):
            size = struct.calcsize(plan_format)
            blob, style, plate, ink, offset = struct.unpack(plan_format, read(plans + index * size, size))
            planned.append((names.get(blob, f'{group}[{index}]'), style, plate, ink, offset, None))
        used = words(lists, '<B', max((offset + plate + ink for _, _, plate, ink, offset, _ in planned), default=0))
        table = dict(points=read(points, 0x10000), lists=used,
                     rings=words(rings, '<H', max(used, default=-1) + 1))
        icons.update((icon[0], build(tables, table, icon)) for icon in planned)
    if not icons:
        raise ValueError('The image has film icon tables but no film icon group')
    return icons


def _numbers(values):
    return '{' + ','.join(str(v) for v in values) + '}'


def render_c(tables, static_symbols=()):
    """C definitions: the shared container, then per group its zero-filled
    icon storage, geometry and `const struct film_icon_group NAME`."""
    c = ['#include "film_icon_geometry.h"',
         'const unsigned int film_icon_headers[FILM_ICON_STYLES][FILM_ICON_HEADER_WORDS] = {'
         + ','.join(_numbers(struct.unpack(f'<{HEADER_BYTES // 4}I', h)) for h in tables['headers']) + '};',
         'const unsigned int film_icon_paints[FILM_ICON_PAINT_WORDS] = ' + _numbers(tables['paints']) + ';',
         'const unsigned int film_icon_path_words[FILM_ICON_PATHS][FILM_ICON_PATH_FIXED_WORDS] = {'
         + ','.join(_numbers(words) for words in tables['path_words']) + '};']
    for name, group in tables['groups'].items():
        for symbol, _, _, _, _, size in group['icons']:
            storage = 'static ' if symbol in static_symbols else ''
            c.append(f'{storage}unsigned char {symbol}[{size}] __attribute__((aligned(8)));')
        c += [f'static const unsigned char {name}_points[] = ' + _numbers(group['points']) + ';',
              f'static const unsigned short {name}_rings[] = ' + _numbers(group['rings']) + ';',
              f'static const unsigned char {name}_lists[] = ' + _numbers(group['lists']) + ';',
              f'static const struct film_icon_plan {name}_plans[] = {{'
              + ','.join(f'{{{symbol},{style},{plate},{ink},{offset}}}'
                         for symbol, style, plate, ink, offset, _ in group['icons']) + '};',
              f'const struct film_icon_group {name} = {{{name}_points, {name}_rings, {name}_lists, '
              f'{name}_plans, {len(group["icons"])}}};']
    return c
