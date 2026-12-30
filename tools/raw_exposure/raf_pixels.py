"""Bounded uncompressed X-Trans RAF metadata and photosite values.

This reads file-declared geometry/black levels. It does not calibrate a sensor,
identify physical CFA phase or establish exposure response.
"""
import struct

WIDTH, HEIGHT = 4992, 3296
PREFIX_BYTES = 2048
CROP = (24, 16, 4896, 3264)


def uncompressed_layout(head, cfa, tiff, *, model):
    if len(head) < 148 or head[:16] != b'FUJIFILMCCD-RAW ':
        raise ValueError('Expected complete native RAF header')
    actual_model = head[28:60].split(b'\0', 1)[0].decode('ascii')
    if actual_model != model:
        raise ValueError('RAF model differs from the selected camera')
    jpeg, jpeg_size, cfa_at, cfa_size, raw_at, raw_size = struct.unpack_from('>6I', head, 84)
    if not (148 <= jpeg < jpeg + jpeg_size <= cfa_at < cfa_at + cfa_size <= raw_at < 2**31
            and jpeg_size >= 2048 and 128 <= cfa_size <= 32768):
        raise ValueError('Unsupported RAF offset table')
    if raw_size != PREFIX_BYTES + WIDTH * HEIGHT * 2:
        raise ValueError('Unsupported/compressed RAF plane')
    if len(cfa) < 128 or struct.unpack_from('>I', cfa)[0] != 10:
        raise ValueError('Invalid CFA header')
    fields, cursor = {}, 4
    for _ in range(9):
        if cursor + 4 > len(cfa):
            raise ValueError('Truncated CFA geometry')
        tag, size = struct.unpack_from('>HH', cfa, cursor)
        cursor += 4
        if tag in fields or cursor + size > len(cfa):
            raise ValueError('Duplicate or truncated CFA geometry')
        fields[tag] = cfa[cursor:cursor + size]
        cursor += size
    if cursor + 4 > len(cfa):
        raise ValueError('Missing native RAF data tag')
    tag, size = struct.unpack_from('>HH', cfa, cursor)
    if tag != 0xc000 or cursor + 4 + size != cfa_size:
        raise ValueError('Native RAF data tag differs from its declared extent')
    if (fields.get(0x100) != struct.pack('>HH', HEIGHT, WIDTH)
            or fields.get(0x110) != struct.pack('>HH', CROP[1], CROP[0])
            or fields.get(0x111) != struct.pack('>HH', CROP[3], CROP[2])
            or len(fields.get(0x131, b'')) != 36):
        raise ValueError('Unsupported CFA geometry/pattern')
    if len(tiff) != PREFIX_BYTES or tiff[:8] != b'II*\0\x08\0\0\0':
        raise ValueError('Unsupported RAF TIFF')

    def directory(offset):
        if not 8 <= offset <= len(tiff) - 2:
            raise ValueError('Invalid RAF TIFF directory')
        count, = struct.unpack_from('<H', tiff, offset)
        end = offset + 2 + count * 12 + 4
        if not 0 < count <= 64 or end > len(tiff):
            raise ValueError('Invalid RAF TIFF directory')
        entries = {}
        for index in range(count):
            tag, kind, size, value = struct.unpack_from('<HHII', tiff, offset + 2 + index * 12)
            if tag in entries:
                raise ValueError('Duplicate RAF TIFF tag')
            entries[tag] = kind, size, value
        if struct.unpack_from('<I', tiff, end - 4)[0] != 0:
            raise ValueError('Chained RAF TIFF directory is unqualified')
        return entries, end

    root, root_end = directory(8)
    pointer = root.get(0xf000)
    if len(root) != 1 or pointer is None or pointer[:2] != (13, 1) or pointer[2] < root_end:
        raise ValueError('Unsupported RAW subdirectory pointer')
    entries, end = directory(pointer[2])
    for tag, value in ((0xf001, WIDTH), (0xf002, HEIGHT), (0xf003, 14), (0xf004, 0),
                       (0xf007, PREFIX_BYTES), (0xf008, WIDTH * HEIGHT * 2)):
        if entries.get(tag) != (4, 1, value):
            raise ValueError(f'Unsupported RAF TIFF tag {tag:#x}')
    black = entries.get(0xf00a)
    if black is None or black[:2] != (4, 36) or not end <= black[2] <= len(tiff) - 144:
        raise ValueError('Unsupported black-level map')
    levels = struct.unpack_from('<36I', tiff, black[2])
    if len(set(levels)) != 1:
        raise ValueError('Unequal per-site black levels require qualified orientation')
    if not 0 <= levels[0] < (1 << 14) - 1:
        raise ValueError('Black level is outside the declared sensor domain')
    pattern = list(reversed(fields[0x131]))
    if set(pattern) != {0, 1, 2}:
        raise ValueError('Unsupported CFA colors')
    return dict(width=WIDTH, height=HEIGHT, samples_offset=raw_at + PREFIX_BYTES,
        raw_offset=raw_at, raw_bytes=raw_size, jpeg_offset=jpeg, jpeg_bytes=jpeg_size,
        cfa_offset=cfa_at, cfa_bytes=cfa_size, pattern=pattern, white=(1 << 14) - 1,
        black=levels[0], crop=list(CROP))


def pixel_summary(payload, layout):
    """Check the complete declared U16 domain and summarize active CFA sites."""
    import numpy as np
    if ((layout['width'], layout['height']) != (WIDTH, HEIGHT)
            or tuple(layout['crop']) != CROP
            or layout['raw_bytes'] != PREFIX_BYTES + WIDTH * HEIGHT * 2
            or layout['samples_offset'] != layout['raw_offset'] + PREFIX_BYTES
            or layout['raw_offset'] < 148
            or layout['raw_offset'] + layout['raw_bytes'] != len(payload)):
        raise ValueError('RAW sample extent differs from its checked layout')
    pattern = np.asarray(layout['pattern'], dtype=np.uint8)
    if pattern.shape != (36,) or set(pattern.tolist()) != {0, 1, 2}:
        raise ValueError('Unsupported CFA colors')
    white, black = layout['white'], layout['black']
    if white != 16383 or not 0 <= black < white:
        raise ValueError('Unqualified RAW code domain')
    plane = np.frombuffer(payload, dtype='<u2', count=WIDTH * HEIGHT,
                          offset=layout['samples_offset']).reshape(HEIGHT, WIDTH)
    minimum, maximum = int(plane.min()), int(plane.max())
    if maximum > white:
        raise ValueError('RAW sample exceeds the declared 14-bit domain')
    x, y, width, height = CROP
    active = plane[y:y + height, x:x + width]
    colors = [dict(color=color, count=0, minimum=white, maximum=0, total=0,
                   above_black=0, at_code_ceiling=0) for color in range(3)]
    for row in range(6):
        for column in range(6):
            values = active[row::6, column::6]
            color = int(pattern[((y + row) % 6) * 6 + (x + column) % 6])
            summary = colors[color]
            summary['count'] += values.size
            summary['minimum'] = min(summary['minimum'], int(values.min()))
            summary['maximum'] = max(summary['maximum'], int(values.max()))
            summary['total'] += int(values.sum(dtype=np.uint64))
            summary['above_black'] += int(np.count_nonzero(values > black))
            summary['at_code_ceiling'] += int(np.count_nonzero(values >= white))
    for summary in colors:
        summary['mean'] = summary.pop('total') / summary['count']
    return dict(raw_sites=WIDTH * HEIGHT, raw_minimum=minimum, raw_maximum=maximum,
        active_xywh=list(CROP), active_sites=width * height, black=black, white=white,
        colors=colors,
        limits='File-declared uncompressed RAW code domain and active CFA statistics only; '
               'no scene/color-phase alignment, exposure response, RAW development or physical calibration claim')
