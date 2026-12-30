"""Project the X-M1 sampling registers into explicit analytic regions."""
from __future__ import annotations


def sampling_program(words, histogram_enabled):
    if len(words) != 58 or any(type(word) is not int or not 0 <= word <= 0xffffffff for word in words):
        raise ValueError('Statistics require 58 U32 configuration words')

    def rectangle(x, y, offset=0):
        return dict(x=(x >> 16) & 0x3fff, y=max(0, ((y >> 16) & 0x1fff) - offset),
                    width=(x & 0x1fff) + 1, height=(y & 0x1fff) + 1)

    def grid(x, y, gaps, offset=0):
        cells = rectangle(x, y, offset)
        cells.update(width=(x & 0x1ff) + 1, height=(y & 0x1ff) + 1)
        return dict(cells=cells, columns=((x >> 12) & 15) + 1, rows=((y >> 12) & 15) + 1,
                    gap_x=gaps & 0x1ff, gap_y=(gaps >> 16) & 0x1ff)

    mode = words[3]

    def color_coordinates(region):
        region = dict(region)
        kind = (mode >> 8) & 7
        if kind == 1:
            offset, shift = (mode >> 24) & 31, (mode >> 16) & 7
            region['y'] = max(0, (max(0, region['y'] - offset) << shift) + offset - 6)
            region['height'] <<= shift
        else:
            region['y'] = max(0, region['y'] - (8 if 2 <= kind <= 4 else 6))
        return region

    color = grid(words[0], words[1], words[2])
    color['cells'] = color_coordinates(color['cells'])
    if (mode >> 8) & 7 == 1:
        color['gap_y'] <<= (mode >> 16) & 7
    columns, rows = rectangle(words[52], words[53]), rectangle(words[54], words[55])
    columns['width'], rows['height'] = (words[52] & 0x1ff) + 1, (words[55] & 0x1ff) + 1
    return dict(color=color,
                color_regions=[color_coordinates(rectangle(words[4+i*2], words[5+i*2])) for i in range(10)],
                contrast=grid(words[24], words[25], words[26], 1),
                contrast_regions=[rectangle(words[27+i*2], words[28+i*2], 1) for i in range(10)],
                phase=grid(words[47], words[48], words[49], 6),
                totals=rectangle(words[50], words[51]),
                columns=dict(cells=columns, columns=((words[52] >> 12) & 15) + 1, rows=1, gap_x=0, gap_y=0),
                rows=dict(cells=rows, columns=1, rows=((words[55] >> 12) & 15) + 1, gap_x=0, gap_y=0),
                histogram=rectangle(words[56], words[57], 1) if histogram_enabled else None)
