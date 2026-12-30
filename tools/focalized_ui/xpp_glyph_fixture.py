"""Encode active XPP atlas cells for the browser from a paused guest's cache and pages."""

import argparse
from pathlib import Path
import struct

PAGE = 256
PAGES = 8
CAPACITY = 512
# One atlas holds CAPACITY glyphs. Merged states of one camera hold more: a whole private-use range.
FIXTURE_CAPACITY = 4096
SUBPIXEL = 8
# ARM32 x70_glyphs with external pages: pointer, fixed glyph table, count.
_CACHE_GLYPH = struct.Struct('<IIBBBBBbbB')
_COUNT_OFFSET = 4 + CAPACITY * _CACHE_GLYPH.size
# The on-disk fixture is independent of the guest's pointers and row pitch.
_FIXTURE_GLYPH = struct.Struct('<IHBBbbB')


def encode(cache: bytes, pages: bytes) -> bytes:
    if len(cache) < _COUNT_OFFSET + 4 or len(pages) != PAGES * PAGE * PAGE:
        raise ValueError('incomplete XPP glyph cache or pages')
    count, = struct.unpack_from('<I', cache, _COUNT_OFFSET)
    if not 0 < count <= CAPACITY:
        raise ValueError('invalid number of XPP glyphs')
    output = bytearray(struct.pack('<4sI', b'XPG1', count))
    keys = set()
    for index in range(count):
        code_and_advance, size, page, x, y, width, height, left, top, density = _CACHE_GLYPH.unpack_from(
            cache, 4 + index * _CACHE_GLYPH.size)
        code, advance = code_and_advance & 0x1fffff, code_and_advance >> 21
        key = (size, code)
        font_height, font_width = size & 0xff, size >> 8
        if (key in keys or not font_width < font_height <= 100 or not 0 <= code <= 0x10ffff or
                page >= PAGES or x + width > PAGE or y + height > PAGE or
                bool(width) != bool(height) or width * height > 10000 or density > 1 or
                advance > 255 * SUBPIXEL or advance % SUBPIXEL):
            raise ValueError(f'invalid XPP glyph at index {index}')
        keys.add(key)
        output.extend(_FIXTURE_GLYPH.pack(code, size, width, height, left, top, advance // SUBPIXEL))
        start = (page * PAGE + y) * PAGE + x
        for row in range(height):
            offset = start + row * PAGE
            output.extend(pages[offset:offset + width])
    return bytes(output)


def merge(*fixtures: bytes) -> bytes:
    """Combine coverage from several states of the same camera and font."""
    records = {}
    for data in fixtures:
        if len(data) < 8:
            raise ValueError('incomplete XPP glyph fixture')
        magic, count = struct.unpack_from('<4sI', data)
        if magic != b'XPG1' or not 0 < count <= FIXTURE_CAPACITY:
            raise ValueError('invalid XPP glyph fixture header')
        offset = 8
        seen = set()
        for _ in range(count):
            if offset + _FIXTURE_GLYPH.size > len(data):
                raise ValueError('incomplete XPP glyph metrics')
            code, size, width, height, *_ = _FIXTURE_GLYPH.unpack_from(data, offset)
            end = offset + _FIXTURE_GLYPH.size + width * height
            key = (code, size)
            if end > len(data) or key in seen:
                raise ValueError(f'invalid XPP glyph record {key}')
            seen.add(key)
            record = data[offset:end]
            if records.setdefault(key, record) != record:
                raise ValueError(f'conflicting XPP glyph U+{code:04X} at size {size:#x}')
            offset = end
        if offset != len(data):
            raise ValueError('trailing bytes in XPP glyph fixture')
    if not 0 < len(records) <= FIXTURE_CAPACITY:
        raise ValueError('merged XPP glyph count exceeds fixture capacity')
    return struct.pack('<4sI', b'XPG1', len(records)) + b''.join(records.values())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('cache', type=Path, help='ARM32 cache metadata with external pages')
    parser.add_argument('pages', type=Path, help='eight contiguous 256×256 coverage pages')
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    args.output.write_bytes(encode(args.cache.read_bytes(), args.pages.read_bytes()))


if __name__ == '__main__':
    main()
