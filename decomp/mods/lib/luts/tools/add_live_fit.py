"""Add a V2 live fit to a prepared X-T20 JSN/LUT or JS4/LU4 pair."""

import argparse
import json
from pathlib import Path
import struct
from zlib import crc32


COMPANIONS = {'.JSN': '.LUT', '.JS4': '.LU4'}
HEADER = struct.Struct('<4sIII')
NODES = 17 ** 3


def integer_rows(value, length, low, high):
    if (not isinstance(value, list) or len(value) != 3 or
            any(not isinstance(row, list) or len(row) != length for row in value)):
        raise ValueError(f'expected three rows of {length} integers')
    if any(type(point) is not int or not low <= point <= high for row in value for point in row):
        raise ValueError(f'expected integer values in {low}..{high}')
    return value


def live_fields(document, look=None):
    if look is not None:
        document = document['looks'][look]['fit']['V2']
    matrix = integer_rows(document['matrix_q10'], 3, -4096, 4095)
    red, green, blue = integer_rows(document['points_u14'], 28, 0, 16383)
    return dict(matrix=[coefficient for row in matrix for coefficient in row],
                red=red, green=green, blue=blue)


def add_fit(recipe, table, fit, look=None):
    if len(table) != HEADER.size + NODES * 4:
        raise ValueError('the companion is not a 17×17×17 FML1 table')
    magic, recipe_crc, table_crc, count = HEADER.unpack_from(table)
    nodes = table[HEADER.size:]
    if (magic, recipe_crc, table_crc, count) != (b'FML1', crc32(recipe), crc32(nodes), NODES):
        raise ValueError('the companion does not match the recipe or its node data')
    document = json.loads(recipe)
    if not isinstance(document, dict):
        raise ValueError('the prepared recipe must be a JSON object')
    document['live'] = live_fields(fit, look)
    updated = (json.dumps(document, separators=(',', ':'), allow_nan=False) + '\n').encode('ascii')
    if len(updated) >= 4095:
        raise ValueError('the updated recipe exceeds the camera parser limit')
    return updated, HEADER.pack(magic, crc32(updated), table_crc, count) + nodes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('recipe', type=Path, help='input .JSN or .JS4 with its companion alongside it')
    parser.add_argument('fit', type=Path, help='V2 fit object or results JSON with --look')
    parser.add_argument('output', type=Path, help='new recipe path with the same extension as the input')
    parser.add_argument('--look', help='look key in a results JSON')
    args = parser.parse_args()
    suffix = args.recipe.suffix.upper()
    if suffix not in COMPANIONS or args.output.suffix.upper() != suffix:
        parser.error('input and output must use the same .JSN or .JS4 extension')
    companion = args.recipe.with_suffix(COMPANIONS[suffix])
    output_companion = args.output.with_suffix(COMPANIONS[suffix])
    try:
        recipe, table = add_fit(args.recipe.read_bytes(), companion.read_bytes(),
                                json.loads(args.fit.read_bytes()), args.look)
        # Exclusive creation preserves the input pair and any previous export.
        with args.output.open('xb') as stream:
            try:
                stream.write(recipe)
                with output_companion.open('xb') as destination:
                    try:
                        destination.write(table)
                    except OSError:
                        output_companion.unlink()
                        raise
            except OSError:
                args.output.unlink()
                raise
    except (OSError, KeyError, TypeError, ValueError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
