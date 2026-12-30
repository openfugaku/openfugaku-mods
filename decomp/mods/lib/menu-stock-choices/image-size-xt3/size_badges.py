"""IMAGE SIZE L, M and S badges drawn from icons/size_*.svg.

Each badge is a plate with its letter cut through it, placed in the cell of a
native IMAGE SIZE record. The vector keeps the record layout those native
views expect: a background rectangle in the palette's background key, then the
plate as one ink path with a 0.75-unit round outline in the outline key. Cell
coordinates run y-down from 0 to -height. No firmware is read.
"""
from dataclasses import dataclass
from pathlib import Path
import struct

DIRECTORY = Path(__file__).resolve().parent
ROOT = DIRECTORY.parents[4]
from tools.gvff import GVFF, Paint, PathRecord  # noqa: E402
from tools.gvff_from_svg import compile_svg  # noqa: E402

LETTERS = ('l', 'm', 's')
SOURCES = {letter: DIRECTORY / 'icons' / f'size_{letter}.svg' for letter in LETTERS}


def _word(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


# Palette keys of the native size records: outline, ink, background.
_PAINTS = (
    (0, 0x1b00, _word(1), 0, 0, _word(1), 0, 0xbad00000, 0),
    (0, 0x1b00, 0, 0, 0, _word(1), 0, 0xbad00000, 0),
    (0, 0x1b00, _word(1), _word(1), _word(1), _word(1), 0, 0xbad00000, 0),
)
# The words an authoring tool stamps per file (an id and a checksum) stay zero.
_HEADER = (0x46465647, 0, 0x00010002, 0x001902cf, 56, 2, 3, 0, 0, 0xfffffffe)
_EVEN_ODD, _NON_ZERO = 0x1900, 0x1901


@dataclass(frozen=True)
class Cell:
    """A native size record's vector size and the plate's top-left box in it."""
    width: float
    height: float
    plate: tuple[float, float, float, float]   # x0, y0, x1, y1, y down
    background_rule: int = _EVEN_ODD


def plate(letter):
    """(segments, top-left points) of the drawn plate, in its own 0..w, 0..h box."""
    vector = compile_svg(SOURCES[letter])
    if len(vector.paths) != 1:
        raise ValueError(f'{SOURCES[letter].name}: the plate is one path')
    path = vector.paths[0]
    _, height = vector.size
    c = path.coordinates
    return path.segments, [(c[i], height - c[i + 1]) for i in range(0, len(c), 2)], vector.size


def badge(letter, cell):
    segments, points, (width, height) = plate(letter)
    x0, y0, x1, y1 = cell.plate
    sx, sy = (x1 - x0) / width, (y1 - y0) / height
    coordinates = [v for x, y in points for v in (x0 + x * sx, -(y0 + y * sy))]
    background = PathRecord(
        [2, 0, 1, 0, 2, 0x29a, cell.background_rule, 0x1800, 0x1700, _word(1), _word(10), 0, 0],
        b'', b'', b'', 0).with_geometry(bytes((2, 4, 4, 4, 0)),
                                        [cell.width, -cell.height, 0, -cell.height, 0, 0, cell.width, 0])
    ink = PathRecord(
        [3, 0, 1, 0, 1, 0x29a, _EVEN_ODD, 0x1801, 0x1701, _word(.75), _word(10), 0, 0],
        b'', b'', b'', 0).with_geometry(segments, coordinates)
    header = struct.pack('<10I4f', *_HEADER, 0, 0, cell.width, -cell.height)
    return GVFF(header, [], [Paint(list(words)) for words in _PAINTS], [background, ink])
