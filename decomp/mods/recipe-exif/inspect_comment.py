#!/usr/bin/env python3
"""Read the recipe comment of a saved camera JPEG and check its EXIF block.

    inspect_comment.py DSCF0001.JPG
"""
import argparse
from io import BytesIO
import struct
import sys
from pathlib import Path

from PIL import Image

EXIF_IFD = 0x8769
USER_COMMENT = 0x9286
THUMBNAIL_OFFSET, THUMBNAIL_LENGTH = 0x201, 0x202
PREFIX = b'ASCII\0\0\0'
TYPE_SIZES = {1: 1, 2: 1, 3: 2, 4: 4, 5: 8, 7: 1, 9: 4, 10: 8}


class ExifError(ValueError):
    pass


def app1(data):
    """The TIFF block of the first APP1 segment: (tiff, byte order, segment end)."""
    if data[:2] != b'\xff\xd8' or data[2:4] != b'\xff\xe1':
        raise ExifError('The JPEG does not start with an APP1 segment')
    length = struct.unpack_from('>H', data, 4)[0]
    if length < 16 or 4 + length > len(data) or data[6:12] != b'Exif\0\0':
        raise ExifError('Malformed Exif APP1 segment')
    tiff = data[12:4 + length]
    order = {b'II': '<', b'MM': '>'}.get(tiff[:2])
    if order is None or struct.unpack_from(order + 'H', tiff, 2)[0] != 42:
        raise ExifError('Bad TIFF header')
    return tiff, order


def read_ifd(tiff, order, offset):
    """(entries, next IFD offset); each entry is (tag, type, count, value bytes)."""
    if offset + 2 > len(tiff):
        raise ExifError(f'IFD at {offset} lies outside the segment')
    count = struct.unpack_from(order + 'H', tiff, offset)[0]
    end = offset + 2 + 12 * count + 4
    if end > len(tiff):
        raise ExifError(f'IFD at {offset} runs past the segment')
    entries = {}
    for index in range(count):
        tag, kind, length, value = struct.unpack_from(order + 'HHII', tiff, offset + 2 + 12 * index)
        size = length * TYPE_SIZES.get(kind, 1)
        if size > 4:
            if value + size > len(tiff):
                raise ExifError(f'Tag {tag:#06x} value lies outside the segment')
            raw = tiff[value:value + size]
        else:
            raw = tiff[offset + 2 + 12 * index + 8:offset + 2 + 12 * index + 8 + size]
        entries[tag] = (kind, length, raw, value)
    return entries, struct.unpack_from(order + 'I', tiff, end - 4)[0]


def structure(data):
    """Parse IFD0, the Exif IFD and the thumbnail IFD; check the thumbnail JPEG.

    Returns the Exif IFD entries. Raises ExifError for anything out of bounds."""
    tiff, order = app1(data)
    first = struct.unpack_from(order + 'I', tiff, 4)[0]
    primary, following = read_ifd(tiff, order, first)
    if EXIF_IFD not in primary:
        raise ExifError('No Exif IFD pointer')
    exif, _ = read_ifd(tiff, order, struct.unpack(order + 'I', primary[EXIF_IFD][2])[0])
    if following:
        thumbnail, _ = read_ifd(tiff, order, following)
        if THUMBNAIL_OFFSET in thumbnail:
            start = struct.unpack(order + 'I', thumbnail[THUMBNAIL_OFFSET][2])[0]
            size = struct.unpack(order + 'I', thumbnail[THUMBNAIL_LENGTH][2])[0]
            if start + size > len(tiff):
                raise ExifError('The thumbnail lies outside the segment')
            picture = tiff[start:start + size]
            if picture[:2] != b'\xff\xd8' or picture[-2:] != b'\xff\xd9':
                raise ExifError('The thumbnail is not a complete JPEG')
            with Image.open(BytesIO(picture)) as image:
                image.load()
    return exif


def recipe_comment(data):
    """The comment text, or None when the file has no UserComment or a blank one.

    A blank comment is the undefined code (eight zero bytes) and only spaces or zeros, as a stock X-Processor 4
    camera writes its fixed 256-byte row. The zero padding after an ASCII text in such a row is not text."""
    exif = structure(data)
    if USER_COMMENT not in exif:
        return None
    kind, length, raw, _ = exif[USER_COMMENT]
    if kind == 7 and raw[:8] == bytes(8) and not raw[8:].strip(b' \0'):
        return None
    if kind != 7 or raw[:8] != PREFIX:
        raise ExifError('UserComment is not ASCII-prefixed undefined data')
    return raw[8:].rstrip(b'\0').decode('ascii')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('jpeg', type=Path)
    comment = recipe_comment(parser.parse_args().jpeg.read_bytes())
    print(comment if comment is not None else 'no recipe comment')


if __name__ == '__main__':
    sys.exit(main())
