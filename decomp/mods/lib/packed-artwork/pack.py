"""Write packed GVFF artwork (include/fm_packed_artwork.h) from a GVFF."""
import struct

from tools.gvff import GVFF

MAGIC = 0x4B434150
EVEN_ODD, NON_ZERO = 0x1900, 0x1901
KINDS = {0: 0, 2: 1, 4: 2, 12: 3}
RULE, SEGMENTS, COORDINATES = 6, 11, 12
# Largest distance, in GVFF units, between a coordinate and its packed value.
TOLERANCE = 1e-4


class PackError(ValueError):
    pass


def number(value):
    out = bytearray()
    while value > 0x7F:
        out.append(value & 0x7F | 0x80)
        value >>= 7
    out.append(value)
    return bytes(out)


def zigzag(value):
    return number(value * 2 if value >= 0 else -value * 2 - 1)


def pack(vector: GVFF, step) -> bytes:
    """The packed bytes of `vector`, whose coordinates are whole multiples of
    `step` (x, y). Refuses artwork that packing would change."""
    if vector.ramps or vector.tail or not vector.paths:
        raise PackError('only solid paints without dashes pack')
    shared = list(vector.paths[0].words)
    shared[RULE] = shared[SEGMENTS] = shared[COORDINATES] = 0
    x = y = 0
    body, largest = bytearray(), 0
    for path in vector.paths:
        words = list(path.words)
        if words[RULE] not in (EVEN_ODD, NON_ZERO):
            raise PackError(f'unsupported fill rule {words[RULE]:#x}')
        words[RULE] = words[SEGMENTS] = words[COORDINATES] = 0
        if words != shared or path.flags != 2:
            raise PackError('packed paths are fills that share one record')
        body += number(len(path.segments) << 1 | (path.words[RULE] == EVEN_ODD))
        kinds = [KINDS[segment] for segment in path.segments] + [0] * (-len(path.segments) % 4)
        body += bytes(a | b << 2 | c << 4 | d << 6 for a, b, c, d in zip(*[iter(kinds)] * 4))
        for px, py in zip(*[iter(path.coordinates)] * 2):
            nx, ny = round(px / step[0]), round(py / step[1])
            if abs(nx * step[0] - px) > TOLERANCE or abs(ny * step[1] - py) > TOLERANCE:
                raise PackError(f'({px}, {py}) is not a multiple of {step}')
            body += zigzag(nx - x) + zigzag(ny - y)
            x, y = nx, ny
        largest = max(largest, len(path.serialize()))
    header = bytearray(vector.header)
    struct.pack_into('<I', header, 4, MAGIC)
    struct.pack_into('<3I', header, 0x14, 0, len(vector.paints), 0)
    opening = bytes(header) + b''.join(struct.pack('<9I', *p.words) for p in vector.paints)
    return (opening + struct.pack('<2f', *step) +
            struct.pack('<13I', *shared) +
            struct.pack('<2I', len(vector.paths), len(opening) + largest) + bytes(body))
