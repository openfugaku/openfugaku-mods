"""Encode a colour rendition as the X-Processor 4's live colour words.

`color_words` returns {register offset: (value, mask)} from the live block's base, as encode.py does for the
X-Processor Pro; the bits outside a mask stay stock's. The layout was read in the X-S10 3.11's own code: the functions
that pack each stage's record into its block and the stock table that names each word's register.

The tone curve is ten cubic Bezier segments of 16 << code input samples, 8192 in all, with 31 control points of 14 bits,
once per channel. The luma bands scale chroma by `intercept + slope * luma / 256` (Q8) in each of five bands of output
luma.
"""

CURVE_EXTENT = 8192
CURVE_SEGMENTS, CURVE_POINTS = 10, 31
UNITY_GAIN = 512                # tone gain, Q9
WB_LIMIT = 0x7fff

# The enable words. A stage that is off passes its input through; these are the live block's film stages.
ENABLE = {
    'white_balance': (0x004, 0), 'tone_gain': (0x004, 8), 'matrix': (0x004, 16), 'curve': (0x004, 24),
    'block21': (0x008, 0), 'stage_530': (0x008, 8), 'chroma': (0x008, 12),
    'bands': (0x008, 20), 'lut': (0x010, 0), 'six_axis': (0x010, 4),
}

GIVEN = {'white_balance', 'tone_gain', 'matrix', 'curve', 'chroma', 'bands'}


def _pack(values, width, signed=False):
    """Pairs of `width`-bit values in one word each, the earlier low; a last odd value has the word alone."""
    limit = 1 << width
    low, high = (-limit // 2, limit // 2) if signed else (0, limit)
    if any(type(value) is not int or not low <= value < high for value in values):
        raise ValueError(f'A colour value does not fit {width} bits')
    fields = [value % limit for value in values]
    mask = limit - 1
    words = []
    for low in range(0, len(fields), 2):
        pair = fields[low:low + 2]
        words.append((sum(value << 16 * i for i, value in enumerate(pair)), sum(mask << 16 * i for i in range(len(pair)))))
    return words


def color_words(*, white_balance, tone_gain, matrix, width_codes, points, chroma, band_bounds, bands, bypass=()):
    """The words of one rendition. white_balance is (R, G, B) in Q8, tone_gain the 40 Q9 points, matrix three rows of
    Q10, chroma a Q10 gain and cross term for each of the two components, bands five (slope, intercept) pairs. `bypass`
    names the stages of ENABLE to switch off; every stage given here is switched on."""
    if (len(white_balance) != 3 or any(not 0 < gain <= WB_LIMIT for gain in white_balance) or len(tone_gain) != 40
            or len(matrix) != 3 or any(len(row) != 3 for row in matrix) or len(width_codes) != CURVE_SEGMENTS
            or sum(16 << code for code in width_codes) != CURVE_EXTENT or len(points) != CURVE_POINTS
            or any(not 0 <= point <= 0x3fff for point in points) or len(chroma) != 4 or len(band_bounds) != 4
            or len(bands) != 5):
        raise ValueError('Invalid X-Processor 4 colour rendition')
    runs = {
        0x108: _pack(white_balance, 15),
        0x200: _pack(tone_gain, 14),
        0x300: [word for row in matrix for word in _pack(row, 13, signed=True)],
        0x400: [(sum(code << 4 * i for i, code in enumerate(width_codes[low:low + 8])),
                 (1 << 4 * len(width_codes[low:low + 8])) - 1) for low in (0, 8)],
        0x534: _pack(chroma, 13, signed=True),
        0x554: [(sum(bound << 8 * i for i, bound in enumerate(band_bounds)), 0xffffffff)],
        0x558: [(slope % 0x800 | intercept << 16, 0x03ff07ff) for slope, intercept in bands],
    }
    for channel in (0x408, 0x448, 0x488):
        runs[channel] = _pack(points, 14)
    result = {start + 4 * i: word for start, words in runs.items() for i, word in enumerate(words)}
    if set(bypass) - set(ENABLE) or set(bypass) & GIVEN:
        raise ValueError('Only a stage without words here can be bypassed')
    for stage in (*GIVEN, *bypass):
        offset, bit = ENABLE[stage]
        value, mask = result.get(offset, (0, 0))
        result[offset] = (value | (stage in GIVEN) << bit, mask | 1 << bit)
    return result
