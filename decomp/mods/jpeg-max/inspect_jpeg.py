#!/usr/bin/env python3
"""Report quantization from saved camera JPEGs without connecting a camera."""
import argparse
import struct
from hashlib import sha256
from pathlib import Path
from PIL import Image, JpegImagePlugin


def fujifilm_quality(image):
    """Read the Fuji quality ASCII tag from the file's own MakerNote IFD."""
    import struct
    maker = image.getexif().get_ifd(0x8769).get(0x927c)
    if not isinstance(maker, bytes) or maker[:8] != b'FUJIFILM' or len(maker) < 14:
        return None
    start = struct.unpack_from('<I', maker, 8)[0]
    if start + 2 > len(maker): return None
    count = struct.unpack_from('<H', maker, start)[0]
    if start + 2 + count*12 > len(maker): return None
    for index in range(count):
        tag, kind, size, offset = struct.unpack_from('<HHII', maker, start + 2 + index*12)
        if tag == 0x1000 and kind == 2 and size > 4 and offset + size <= len(maker):
            return maker[offset:offset+size].rstrip(b'\0 ').decode('ascii')
    return None


def embedded_preview(raf):
    """Return the checked embedded JPEG from an X70 RAF header."""
    if len(raf) < 0x5c or raf[:16] != b'FUJIFILMCCD-RAW ':
        raise ValueError('Expected an X70 RAF file')
    offset, length = struct.unpack_from('>II', raf, 0x54)
    if offset < 0x5c or length < 4 or offset + length > len(raf):
        raise ValueError('RAF embedded JPEG bounds are invalid')
    preview = raf[offset:offset + length]
    if preview[:2] != b'\xff\xd8' or preview[-2:] != b'\xff\xd9':
        raise ValueError('RAF embedded image is not a complete JPEG')
    return preview


def quantization_tables(image):
    """Return the complete quantization tables in a stable, immutable shape."""
    return {key: tuple(table) for key, table in image.quantization.items()}


def is_all_ones(tables):
    return set(tables) == {0, 1} and all(table == (1,) * 64 for table in tables.values())


def inspect(path):
    with Image.open(path) as image:
        if image.format != 'JPEG':
            raise ValueError('Expected a JPEG file: '+str(path))
        image.load()
        tables=quantization_tables(image)
        return dict(file=str(path),sha256=sha256(path.read_bytes()).hexdigest(),
            width=image.width,height=image.height,sampling=JpegImagePlugin.get_sampling(image),
            all_ones=is_all_ones(tables),quality=fujifilm_quality(image),tables={str(key):dict(min=min(table),max=max(table)) for key,table in tables.items()})


def main():
    import json
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('files',type=Path,nargs='+')
    parser.add_argument('--require-max',action='store_true',help='fail unless every file has two all-ones tables')
    args=parser.parse_args()
    results=[inspect(path) for path in args.files]
    print(json.dumps(results,indent=2))
    if args.require_max and not all(row['all_ones'] for row in results):
        parser.exit(1,'A saved JPEG does not contain ULTRAFINE quantization tables.\n')


if __name__=='__main__':
    main()
