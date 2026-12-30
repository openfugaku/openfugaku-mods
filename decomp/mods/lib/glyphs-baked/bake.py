#!/usr/bin/env python3
"""Bake glyphs of open-licensed fonts into the read-only table lib/glyphs-baked reads.

    bake.py --spec font.json --out DIR [--symbol NAME] [--inputs RECEIPT]
    bake.py --spec font.json --report

A spec names the fonts, the cell heights and the code points:

    {
      "em_per_cell": 1.0,
      "sizes": [28, 35],
      "faces": [
        {"font": "usermanual/assets/fonts/SourceSans3-Regular.ttf",
         "codes": ["U+0020-007E", "U+00B1"]}
      ]
    }

Font paths are relative to the repository. A code point is drawn from the
first face that lists it; a listed code point its font lacks fails the bake.
Each size is one strike: the glyphs of every listed code point in a cell that
many pixels high, with the first face's capital H centered in the cell, and
the first face's missing-glyph shape for any other code point.

The table (format 1, little-endian, read in place):

    header   "FMBG", u16 format, u16 strikes, u32 bytes, u32 0
    strike   u32 size key, u8 baseline, u8 bits per pixel, u16 ranges,
             u32 ranges offset, u32 glyphs offset, u32 glyphs,
             u32 coverage offset, u32 coverage bytes, u16 missing glyph, u16 0
    range    u32 first code, u16 codes, u16 first glyph
    glyph    u32 coverage offset in the strike, u16 advance in 1/8 pixel,
             u8 width, u8 height, i8 left, i8 top, u16 0

Strikes are sorted by size key and ranges by code. Coverage is 4 bits per
pixel, rows from the top, the first pixel in the low half of a byte, and
each glyph starts on a byte. `left` and `top` place the ink from the pen
position and the top of the cell.

--out writes NAME.c (default fm_baked_font.c) defining
`const unsigned char NAME[]` and `const unsigned int NAME_bytes`.

With --pages it writes the same glyphs as lib/glyphs' cache holds them, for
lib/glyphs-baked/pages: `const struct x70_glyph NAME_glyphs[]` sorted by size
and code with `NAME_glyph_count`, and `const unsigned char NAME_pages[]` with
`NAME_pages_bytes`, 8-bit rows of 256 pixels. That form has no missing-glyph
shape and holds at most 512 glyphs on 8 pages.
Rasterization is Pillow's FreeType, which uv.lock pins.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[4]
FORMAT = 1
BITS = 4
NO_GLYPH = 0xffff
# A code point no font maps: plane 16 private use.
UNMAPPED = 0x10fffd


class BakeError(Exception):
    pass


def parse_codes(entries):
    codes = set()
    for entry in entries:
        if not isinstance(entry, str) or not entry.startswith("U+"):
            raise BakeError(f"code points are written U+XXXX or U+XXXX-YYYY: {entry!r}")
        first, _, last = entry[2:].partition("-")
        first, last = int(first, 16), int(last or first, 16)
        if not first <= last <= 0x10ffff:
            raise BakeError(f"invalid code point range: {entry}")
        codes.update(range(first, last + 1))
    return codes


def read_spec(path):
    spec = json.loads(Path(path).read_text())
    sizes = spec.get("sizes")
    if not isinstance(sizes, list) or not sizes or any(type(size) is not int or not 4 <= size <= 100 for size in sizes):
        raise BakeError(f"{path}: sizes must list cell heights from 4 to 100")
    if len(set(sizes)) != len(sizes):
        raise BakeError(f"{path}: a size is listed twice")
    faces = spec.get("faces")
    if not isinstance(faces, list) or not faces:
        raise BakeError(f"{path}: faces must list at least one font")
    scale = spec.get("em_per_cell", 1.0)
    if not isinstance(scale, (int, float)) or not 0.5 <= scale <= 1.5:
        raise BakeError(f"{path}: em_per_cell must be between 0.5 and 1.5")
    out, taken = [], set()
    for face in faces:
        font = Path(face["font"])
        if font.is_absolute() or ".." in font.parts or not (ROOT / font).is_file():
            raise BakeError(f"{path}: font must be a file in the repository: {font}")
        codes = parse_codes(face["codes"]) - taken
        taken |= codes
        out.append((font, sorted(codes)))
    return dict(sizes=sorted(sizes), scale=float(scale), faces=out)


def fonts_of(spec):
    return [font for font, _ in spec["faces"]]


def _crop(mask, offset):
    """The ink of a Pillow glyph mask: (width, height, left, top, bytes), top from the baseline."""
    from PIL import Image

    if not mask.size[0] or not mask.size[1]:
        return 0, 0, 0, 0, b""
    image = Image.frombytes("L", mask.size, bytes(mask))
    box = image.getbbox()
    if box is None:
        return 0, 0, 0, 0, b""
    image = image.crop(box)
    return image.width, image.height, offset[0] + box[0], offset[1] + box[1], image.tobytes()


def quantize(alpha):
    """8-bit coverage as the table's 4-bit levels."""
    return bytes((value * 15 + 127) // 255 for value in alpha)


def pack_coverage(levels):
    packed = bytearray((len(levels) + 1) // 2)
    for index, level in enumerate(levels):
        packed[index >> 1] |= level << (4 * (index & 1))
    return bytes(packed)


def bake_strikes(spec):
    """[{size, baseline, glyphs: {code: glyph}, missing: glyph}], a glyph being
    (advance in 1/8 pixel, width, height, left, top, 4-bit levels)."""
    import freetype
    from PIL import ImageFont

    strikes = []
    for size in spec["sizes"]:
        pixels = size * spec["scale"]
        glyphs, baseline, missing = {}, None, None
        for font, codes in spec["faces"]:
            path = str(ROOT / font)
            face = freetype.Face(path)
            drawn = ImageFont.truetype(path, pixels, layout_engine=ImageFont.Layout.BASIC)

            def glyph(code):
                mask, offset = drawn.getmask2(chr(code), mode="L", anchor="ls")
                width, height, left, top, alpha = _crop(mask, offset)
                advance = round(drawn.getlength(chr(code)) * 8)
                top += baseline
                if not (0 <= advance <= 0xffff and width <= 255 and height <= 255
                        and -128 <= left <= 127 and -128 <= top <= 127):
                    raise BakeError(f"{font}: U+{code:04X} at {size} is outside the glyph record's range")
                return advance, width, height, left, top, quantize(alpha)

            if baseline is None:
                # The first face places every face: its capital H is centered in the cell.
                capital = -drawn.getbbox("H", anchor="ls")[1]
                if capital <= 0:
                    raise BakeError(f"{font}: no capital H to place the baseline with")
                baseline = (size + capital) // 2
                if face.get_char_index(UNMAPPED):
                    raise BakeError(f"{font}: maps U+{UNMAPPED:X}, which the bake draws as the missing glyph")
                missing = glyph(UNMAPPED)
            for code in codes:
                if not face.get_char_index(code):
                    raise BakeError(f"{font}: no glyph for U+{code:04X}")
                glyphs[code] = glyph(code)
        strikes.append(dict(size=size, baseline=baseline, glyphs=glyphs, missing=missing))
    return strikes


def _ranges(codes):
    out, glyph = [], 0
    for code in codes:
        if out and out[-1][0] + out[-1][1] == code and out[-1][1] < 0xffff:
            out[-1][1] += 1
        else:
            out.append([code, 1, glyph])
        glyph += 1
    return out


def _align(blob, to=4):
    blob += bytes(-len(blob) % to)


def encode(strikes):
    """The table for baked strikes, and one row per strike for a report."""
    strikes = sorted(strikes, key=lambda strike: strike["size"])
    blob = bytearray(16 + 32 * len(strikes))
    headers, rows, range_tables = [], [], {}
    for strike in strikes:
        codes = sorted(strike["glyphs"])
        if len(codes) + 1 >= NO_GLYPH:
            raise BakeError("a strike holds fewer than 65,535 glyphs")
        ranges = _ranges(codes)
        key = tuple(map(tuple, ranges))
        if key not in range_tables:
            # Strikes of one code point set share one range table.
            range_tables[key] = len(blob)
            for first, count, glyph in ranges:
                blob += struct.pack("<IHH", first, count, glyph)
        records, coverage = bytearray(), bytearray()
        for advance, width, height, left, top, levels in [*(strike["glyphs"][code] for code in codes),
                                                         strike["missing"]]:
            records += struct.pack("<IHBBbbH", len(coverage), advance, width, height, left, top, 0)
            coverage += pack_coverage(levels)
        glyphs_at = len(blob)
        blob += records
        coverage_at = len(blob)
        blob += coverage
        _align(blob)
        headers.append(struct.pack("<IBBHIIIIIHH", strike["size"], strike["baseline"], BITS, len(ranges),
                                   range_tables[key], glyphs_at, len(codes) + 1, coverage_at, len(coverage),
                                   len(codes), 0))
        rows.append(dict(size=strike["size"], baseline=strike["baseline"], glyphs=len(codes) + 1,
                         ranges=len(ranges), record_bytes=len(records), coverage_bytes=len(coverage)))
    blob[:16] = struct.pack("<4sHHII", b"FMBG", FORMAT, len(strikes), len(blob), 0)
    for index, header in enumerate(headers):
        blob[16 + 32 * index:48 + 32 * index] = header
    return bytes(blob), rows


PAGE = 256
PAGES = 8
CACHE_GLYPHS = 512


def encode_pages(strikes):
    """Baked strikes as lib/glyphs' own cache holds them: cells sorted by size and code, and
    8-bit pages of 256 by 256 pixels with each cell packed on shelves inside a one-pixel border.
    Returns (cells, pixels): a cell is (code, size, page, x, y, width, height, left, top, advance
    in whole pixels), and pixels are the pages' rows down to the last one used."""
    cells, pixels = [], bytearray()
    page, shelf_x, shelf_y, shelf_height = 0, 0, 0, 0
    # Tallest first, so a shelf holds cells of nearly one height.
    order = sorted(((strike, code) for strike in strikes for code in strike["glyphs"]),
                   key=lambda item: (-item[0]["glyphs"][item[1]][2], item[0]["size"], item[1]))
    for strike, code in order:
        advance, width, height, left, top, levels = strike["glyphs"][code]
        if advance % 8 or advance // 8 > 255:
            raise BakeError(f"U+{code:04X} at {strike['size']}: lib/glyphs keeps whole-pixel advances up to 255")
        cell_width, cell_height = width + 2, height + 2
        if shelf_x + cell_width > PAGE:
            shelf_x, shelf_y, shelf_height = 0, shelf_y + shelf_height, 0
        if shelf_y + cell_height > PAGE:
            page, shelf_x, shelf_y, shelf_height = page + 1, 0, 0, 0
        if page >= PAGES or len(cells) >= CACHE_GLYPHS:
            raise BakeError(f"lib/glyphs' cache holds {CACHE_GLYPHS} glyphs on {PAGES} pages; bake fewer sizes or codes")
        x, y = shelf_x + 1, shelf_y + 1
        end = (page * PAGE + shelf_y + cell_height) * PAGE
        pixels += bytes(max(0, end - len(pixels)))
        for row in range(height):
            at = (page * PAGE + y + row) * PAGE + x
            pixels[at:at + width] = bytes(level * 17 for level in levels[row * width:(row + 1) * width])
        cells.append((code, strike["size"], page, x, y, width, height, left, top, advance // 8))
        shelf_x += cell_width
        shelf_height = max(shelf_height, cell_height)
    return sorted(cells, key=lambda cell: (cell[1], cell[0])), bytes(pixels)


def c_pages_source(cells, pixels, symbol, spec_name):
    lines = [f"/* Generated by decomp/mods/lib/glyphs-baked/bake.py from {spec_name}; do not edit. */",
             '#include "x70_glyphs.h"', "",
             f"const struct x70_glyph {symbol}_glyphs[{len(cells)}] = {{"]
    lines += [f"    {{.code = {code}, .size = {size}, .page = {page}, .x = {x}, .y = {y}, .w = {width}, "
              f".h = {height}, .left = {left}, .top = {top}, .advance = {advance * 8}}},"
              for code, size, page, x, y, width, height, left, top, advance in cells]
    lines += ["};", f"const unsigned int {symbol}_glyph_count = {len(cells)};",
              f"const unsigned char {symbol}_pages[{len(pixels)}] __attribute__((aligned(8))) = {{"]
    lines += ["    " + ",".join(map(str, pixels[at:at + 64])) + "," for at in range(0, len(pixels), 64)]
    lines += ["};", f"const unsigned int {symbol}_pages_bytes = {len(pixels)};", ""]
    return "\n".join(lines)


def c_source(blob, symbol, spec_name):
    lines = [f"/* Generated by decomp/mods/lib/glyphs-baked/bake.py from {spec_name}; do not edit. */",
             f"const unsigned char {symbol}[{len(blob)}] __attribute__((aligned(8))) = {{"]
    lines += ["    " + ",".join(map(str, blob[at:at + 32])) + "," for at in range(0, len(blob), 32)]
    lines += ["};", f"const unsigned int {symbol}_bytes = {len(blob)};", ""]
    return "\n".join(lines)


def receipt(paths):
    """{repository-relative path: SHA-256} of the files a bake read."""
    return {str(Path(path).resolve().relative_to(ROOT)): hashlib.sha256(Path(path).read_bytes()).hexdigest()
            for path in paths}


def main(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--spec", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--symbol", default="fm_baked_font")
    parser.add_argument("--inputs", type=Path, help="write the files read, for the build graph")
    parser.add_argument("--report", action="store_true", help="print the bytes of each strike")
    parser.add_argument("--pages", action="store_true",
                        help="write the glyphs as filled pages of lib/glyphs' cache instead of a table")
    args = parser.parse_args(arguments)
    try:
        spec = read_spec(args.spec)
        strikes = bake_strikes(spec)
        blob, rows = encode(strikes)
        source = c_source(blob, args.symbol, args.spec.name)
        if args.pages:
            cells, pixels = encode_pages(strikes)
            source = c_pages_source(cells, pixels, args.symbol, args.spec.name)
    except BakeError as error:
        raise SystemExit(str(error))
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
        (args.out / f"{args.symbol}.c").write_text(source)
    if args.inputs:
        args.inputs.write_text(json.dumps(receipt([args.spec, Path(__file__), ROOT / "uv.lock",
                                                   *(ROOT / font for font in fonts_of(spec))]), sort_keys=True))
    if args.report:
        for row in rows:
            print(f"size {row['size']:3}: {row['glyphs']} glyphs, baseline {row['baseline']}, "
                  f"{row['record_bytes']} record bytes, {row['coverage_bytes']} coverage bytes")
        print(f"table: {len(blob)} bytes")
        if args.pages:
            print(f"pages: {len(cells)} glyphs of {12 * len(cells)} bytes, {len(pixels)} pixel bytes")


if __name__ == "__main__":
    main(sys.argv[1:])
