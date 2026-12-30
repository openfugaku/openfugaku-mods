"""Film-simulation stage of the FFF19000 image-parameter bank: register
layout, encoding and the pixel model, the RAW conversion's integer arithmetic.

The firmware keeps a RAM shadow of the bank at SHADOW and copies it to the
registers through the 56 descriptors at DESCRIPTORS (dest u32, source offset
u32, word count u16, pad u16).
"""
import json
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]
BASE = 0xfff19000
SHADOW = 0x1524494
SHADOW_BYTES = 0x180
DESCRIPTORS, DESCRIPTOR_COUNT = 0xb5c080, 56

# struct film_recipe (decomp/mods/lib/films/picker/include/film_sims.h), 116 bytes.
RECIPE = struct.Struct('<9h4h4B5h5H9Bx28H')


def _firmware(address, size):
    manifest = json.loads((ROOT/'firmware/mapped/manifest.json').read_text())
    for section in manifest['sections']:
        if section['name'] in ('section4', 'section5'):
            raw = (ROOT/section['file']).read_bytes()
            base = section['address']
            if base <= address and address+size <= base+len(raw):
                return raw[address-base:address-base+size]
    raise ValueError(f'{address:#x} not in mapped firmware')


def shadow_map():
    """{register offset: shadow byte offset} for every canonical word."""
    out = {}
    raw = _firmware(DESCRIPTORS, DESCRIPTOR_COUNT*12)
    for dest, source, count, pad in struct.iter_unpack('<IIHH', raw):
        if pad or not BASE <= dest < BASE+0x1000:
            raise ValueError('unexpected descriptor')
        for i in range(count):
            out[dest-BASE+4*i] = source+4*i
    return out


def registers_from_shadow(shadow):
    """Register words (relative offsets) from SHADOW_BYTES of shadow RAM."""
    if len(shadow) < SHADOW_BYTES:
        raise ValueError('short shadow')
    return {o: struct.unpack_from('<I', shadow, s)[0] for o, s in sorted(shadow_map().items())}


def _signed(value, bits):
    value &= (1 << bits)-1
    return value - (1 << bits) if value >> (bits-1) else value


# The four bounds at 0x640 and the five (shift, gain) words at 0x644..0x654 are luma
# bands: the band is chosen by output luma, and it scales chroma only.


def decode(registers):
    """Film groups from register words keyed by relative offset."""
    r = registers
    matrix = []
    for row in range(3):
        a, b = r[0x400+8*row], r[0x404+8*row]
        matrix.append([_signed(a, 13), _signed(a >> 16, 13), _signed(b, 13)])
    widths = [(r[0x500] >> (4*i)) & 0xf for i in range(8)] + [r[0x504] & 0xf]
    points = []
    for o in range(0x508, 0x540, 4):
        points += [r[o] & 0x3fff, (r[o] >> 16) & 0x3fff]
    chroma = [_signed(r[0x604], 13), _signed(r[0x604] >> 16, 13),
              _signed(r[0x608], 13), _signed(r[0x608] >> 16, 13)]
    bounds = [(r[0x640] >> (8*i)) & 0xff for i in range(4)]
    bands = [dict(shift=_signed(r[o], 11), gain=(r[o] >> 16) & 0x3ff) for o in range(0x644, 0x658, 4)]
    return dict(matrix_q10=matrix, curve_widths=widths, curve_points=points,
                chroma_q10=chroma, luma_band_bounds=bounds, luma_bands=bands)


def pack_recipe(matrix, chroma, bounds, corrections, gains, segments, points):
    return RECIPE.pack(*matrix, *chroma, *bounds, *corrections, *gains, *segments, *points)


def unpack_recipe(raw):
    v = RECIPE.unpack(raw)
    return dict(matrix=list(v[:9]), chroma=list(v[9:13]), bounds=list(v[13:17]),
                corrections=list(v[17:22]), gains=list(v[22:27]), segments=list(v[27:36]),
                points=list(v[36:]))


T_BITS = 9


def bezier(points, widths, x):
    """The engine's piecewise cubic Bezier at integer inputs x: segment k spans
    widths[k] inputs from the previous segment's end and is the Bezier through
    points 3k..3k+3, t quantized to 9 bits, result rounded; inputs past the last
    segment take the last point."""
    import numpy as np
    p = np.asarray(points, np.int64)
    x = np.asarray(x, np.int64)
    out = np.full(x.shape, p[-1], np.int64)
    start, s = 0, 1 << T_BITS
    for k, n in enumerate(widths):
        m = (x >= start) & (x < start + n)
        t = ((x[m] - start) << T_BITS) // n
        u = s - t
        a, b, c, d = p[3*k:3*k+4]
        out[m] = (u**3*a + 3*u*u*t*b + 3*u*t*t*c + t**3*d + (s**3 >> 1)) >> (3*T_BITS)
        start += n
    return out


def curve_lut(decoded):
    """Tone curve A over the 12-bit input (4096 u14 entries): segment k spans
    16 << width_k inputs (the firmware's reader 0x1337694)."""
    import numpy as np
    return bezier(decoded['curve_points'], [16 << (w & 7) for w in decoded['curve_widths']], np.arange(4096))


# Film-stage pixel model: the RAW conversion's arithmetic, bit-exact on all 38552 flat
# calibration patches of nine sessions.
TABLE_WIDTHS = (64, 64, 128, 256, 512, 1024, 2048)     # gain-table Bezier segments over b
# The words render() reads (relative offsets).
MODEL_WORDS = tuple(range(0x304, 0x330, 4)) + tuple(range(0x400, 0x418, 4)) + \
    tuple(range(0x500, 0x540, 4)) + (0x604, 0x608) + tuple(range(0x640, 0x658, 4))
# A live sensor frame's film words, in the emulator's Film GROUPS order: the
# model words, then the toning registers.
FRAME_WORDS = MODEL_WORDS + (0x628, 0x62c, 0x63c)
# White balance: per-channel linear gains on the input, before the gain table
# (25 % steps measure 25.0-25.3 %,
# predictions within ~1 level). R = 0x200 low, G = 0x200 high, B = 0x204 low, 15-bit.
WB_WORDS = (0x200, 0x204)


# Still engine (FFF44000): the photo pass
# programs the same encodings at other offsets (DriverHarness, stock builders, kind 2
# vs kind 15). Live group start -> (still offset, words).
STILL_BASE = 0xfff44000
STILL_GROUPS = {0x300: (0x104, 12), 0x400: (0x304, 6), 0x500: (0x31c, 17), 0x600: (0x520, 22)}
STILL_FIRST_FILTER_ENABLE = 0x300     # bit 0 matrix, 8 curve A, 16 mode 7, 24 curves B/C
STILL_CURVE_B, STILL_CURVE_C = 0x360, 0x398    # 14 point words each, segments of curve A
STILL_PRE_CURVE = 0x134               # control block: exponents, 0x138, 14 point words at 0x13c


# The photo pass's ten copy tables, in lib/development/exr2/registers order (still_register_table):
# (name, table address, entries). Entries are (register, source byte offset, words).
STILL_TABLES = (('first_filter', 0xb5c50c, 13), ('region', 0xb5bdd4, 31), ('control', 0xb5c5cc, 6),
                ('window', 0xb5bd8c, 6), ('input', 0xb5c614, 12), ('coefficients', 0xb5bf48, 11),
                ('dimensions', 0xb5bc78, 22), ('origin', 0xb5c6a4, 6), ('secondary_table', 0xb5c848, 5),
                ('second_filter', 0xb5c5a8, 3), ('lmo', 0xb5c6ec, 28))


def still_register_map():
    """{register address: (table index, block byte offset)} for the photo pass's copies."""
    out = {}
    for index, (_, address, count) in enumerate(STILL_TABLES):
        for dest, source, words, pad in struct.iter_unpack('<IIHH', _firmware(address, count*12)):
            for i in range(words):
                out[dest+4*i] = (index, source+4*i)
    return out


def still_offset(live_offset):
    """FFF44000 offset of a live FFF19000 film word, or None."""
    for start, (still, count) in STILL_GROUPS.items():
        if start <= live_offset < start + 4*count:
            return still + live_offset - start
    return None


def to_still(words):
    """Still-engine words {FFF44000 offset: value} for live film words {offset: value}."""
    return {still_offset(o): v for o, v in words.items() if still_offset(o) is not None}


def wb_gains(registers):
    """(R, G, B) white-balance gains of 0x200/0x204."""
    import numpy as np
    return np.array([registers[0x200] & 0x7fff, registers[0x200] >> 16 & 0x7fff, registers[0x204] & 0x7fff], float)


def table_values(registers):
    """The 22 13-bit gain-table values of 0x304..0x32C (low half first)."""
    return [v for i in range(11) for v in (registers[0x304+4*i] & 0x1fff, registers[0x304+4*i] >> 16 & 0x1fff)]


def table_gain(registers, x):
    """Q9 gain of the brightness table for 12-bit values x (..., 3): its 22 entries
    are the control points of seven Bezier segments over b = (3R + 7G + 6B) >> 4."""
    import numpy as np
    x = np.asarray(x, np.int64)
    return bezier(table_values(registers), TABLE_WIDTHS, (3*x[..., 0] + 7*x[..., 1] + 6*x[..., 2]) >> 4)


def ycbcr(rgb8, decoded, hue=None, tone=None):
    """8-bit RGB -> (Y, Cb, Cr) 0..255: BT.601 luma, the chroma 2x2 (per-term >> 8)
    clipped to signed 10 bits, scaled by the luma band of Y and the hue stage
    `hue` (hue_stage(), Q10 gain) when given. `tone` (toning()) is added to the
    chroma before that scale, faded in over its luma ramps."""
    import numpy as np
    r, g, b = (np.asarray(rgb8, np.int64)[..., i] for i in range(3))
    y = (((306*r) >> 7) + ((601*g) >> 7) + ((117*b) >> 7) + 4) >> 3
    c0, c1, c2, c3 = decoded['chroma_q10']
    db, dr = b - y, r - y
    cb = np.clip(((((c2*db) >> 8) + ((c3*dr) >> 8))*578) >> 10, -512, 511)     # quarter levels
    cr = np.clip(((((c0*dr) >> 8) + ((c1*db) >> 8))*730) >> 10, -512, 511)
    band = np.searchsorted(np.asarray(decoded['luma_band_bounds']), y, side='right')
    f = np.array([z['gain'] for z in decoded['luma_bands']], np.int64)[band] + \
        ((np.array([z['shift'] for z in decoded['luma_bands']], np.int64)[band]*y) >> 8)     # Q8
    if hue is not None:
        f = (f*np.rint(hue_gain(hue, cb, cr)*1024).astype(np.int64)) >> 10
    if tone is not None:
        pair, (low, high) = tone
        ramp = lambda n, d: np.clip(n, 0, d) if d > 0 else 1
        weight, span = ramp(y, low)*ramp(255 - y, high), max(low, 1)*max(high, 1)
        faded = [np.sign(t)*(abs(t)*weight//span) for t in pair]      # toward zero, as the emulator divides
        cb, cr = np.clip(cb + faded[0], -512, 511), np.clip(cr + faded[1], -512, 511)
    return (y, np.clip(128 + ((cb*f + 512) >> 10), 0, 255), np.clip(128 + ((cr*f + 512) >> 10), 0, 255))


def develop(registers, w, hue=None, tone=None):
    """(Y, Cb, Cr) 0..255 for 14-bit white-balanced values w (..., 3) under the film
    words `registers`: table gain, matrix, curve A, 8-bit RGB, ycbcr (with the
    still hue stage `hue` and the still's toning `tone`)."""
    import numpy as np
    d = decode(registers)
    w = np.asarray(w, np.int64)
    g = table_gain(registers, np.minimum(w >> 2, 4095))
    x = np.minimum((w*g[..., None]) >> 11, 4095)
    x = matrix(d['matrix_q10'], x)
    return ycbcr(curve_lut(d)[x] >> 6, d, hue, tone)


def matrix(matrix_q10, x):
    """Color matrix on 12-bit values x (..., 3): each Q10 product floored to 3
    fractional bits (>> 7), the three summed, rounded (+4 >> 3) and clipped to 0..4095,
    the same per-term form as the luma."""
    import numpy as np
    m = np.asarray(matrix_q10, np.int64)
    x = np.asarray(x, np.int64)
    terms = (m * x[..., None, :]) >> 7
    return np.clip((terms.sum(-1) + 4) >> 3, 0, 4095)


def render(registers, lin, wb_reference=None):
    """Live-view (Y, Cb, Cr) on 0..255 / -128..127 for scene linear RGB `lin`
    (H x W x 3, 12-bit curve-input units, before the gain table) under the
    FFF19000 words `registers` (relative offset -> word): develop() on the 14-bit
    values round(4 lin). `lin` is white balanced with the gains `wb_reference`
    (R, G, B, as wb_gains); when given, the registers' own gains replace them
    (lin * gains / wb_reference)."""
    import numpy as np
    if wb_reference is not None:
        lin = lin*(wb_gains(registers)/np.asarray(wb_reference, float))
    y, cb, cr = develop(registers, np.clip(np.round(np.asarray(lin)*4), 0, 16383))
    return y, cb - 128, cr - 128


def pack_yycbcr(y, cb, cr):
    """Packed live-view plane: per pixel pair Y0 Y1 Cb Cr, chroma averaged, full range."""
    import numpy as np
    out = np.empty(y.shape[:1] + (y.shape[1]//2, 4), np.uint8)
    out[..., 0] = np.clip(np.round(y[:, 0::2]), 0, 255)
    out[..., 1] = np.clip(np.round(y[:, 1::2]), 0, 255)
    out[..., 2] = np.clip(np.round((cb[:, 0::2]+cb[:, 1::2])/2+128), 0, 255)
    out[..., 3] = np.clip(np.round((cr[:, 0::2]+cr[:, 1::2])/2+128), 0, 255)
    return out.tobytes()


def unpack_yycbcr(raw, width=720, height=480):
    import numpy as np
    f = np.frombuffer(raw, np.uint8).reshape(height, width//2, 4).astype(float)
    return (f[..., :2].reshape(height, width), np.repeat(f[..., 2]-128, 2, 1), np.repeat(f[..., 3]-128, 2, 1))


def scene_from_capture(frame, registers, iterations=20):
    """Scene linear RGB (12-bit units, before the gain table) from a live-view capture
    (Y, Cb, Cr) taken under `registers` (identity matrix and chroma): undoes the luma
    bands, chroma scales and luma weights in floating point, takes each 8-bit value
    as the middle of its curve bin and undoes the curve and the gain table."""
    import numpy as np
    y, cb, cr = frame
    d = decode(registers)
    if d['matrix_q10'] != [[1024, 0, 0], [0, 1024, 0], [0, 0, 1024]] or d['chroma_q10'] != [1024, 0, 1024, 0]:
        raise ValueError('scene reconstruction needs identity matrix and chroma')
    band = np.searchsorted(np.asarray(d['luma_band_bounds']), np.clip(np.round(y), 0, 255), side='right')
    f = (np.array([z['gain'] for z in d['luma_bands']])[band] +
         np.array([z['shift'] for z in d['luma_bands']])[band]*y/256)/256
    r = y + cr/f*1024/730
    b = y + cb/f*1024/578
    g = (1024*y - 306*r - 117*b)/601
    c = np.clip(np.stack([r, g, b], -1), 0, 255)*64 + 32
    observed = np.interp(c, curve_lut(d), np.arange(4096))
    lin = observed.copy()
    for _ in range(iterations):
        lin = observed/(table_gain(registers, np.clip(np.round(lin), 0, 4095))/512)[..., None]
    return lin


def encode(matrix_q10, curve_widths, curve_points, chroma_q10, luma_band_bounds, luma_bands):
    """Register words (relative offsets) for the film groups; inverse of decode.
    luma_band_bounds: four bytes; luma_bands: five (shift, gain) pairs."""
    s13 = lambda v: v & 0x1fff
    out = {}
    for row in range(3):
        a, b, c = matrix_q10[row]
        out[0x400+8*row] = s13(a) | s13(b) << 16
        out[0x404+8*row] = s13(c)
    w = list(curve_widths)
    out[0x500] = sum((w[i] & 0xf) << (4*i) for i in range(8))
    out[0x504] = w[8] & 0xf
    p = list(curve_points)
    for i, o in enumerate(range(0x508, 0x540, 4)):    # 0x540 is not a curve word
        out[o] = (p[2*i] & 0x3fff) | (p[2*i+1] & 0x3fff) << 16
    c = chroma_q10
    out[0x604] = s13(c[0]) | s13(c[1]) << 16
    out[0x608] = s13(c[2]) | s13(c[3]) << 16
    out[0x640] = sum((b & 0xff) << (8*i) for i, b in enumerate(luma_band_bounds))
    for i, (shift, gain) in enumerate(luma_bands):
        out[0x644+4*i] = (shift & 0x7ff) | (gain & 0x3ff) << 16
    return out


# Hue stage (FFF44500 bit 12, FFF44544..5c). An
# approximate fit to the X-E2S 1.11 camera measurements (decomp/mods/hue-stage-probe/README.md,
# card 4's 120-patch hue map), not a recovered law. Luma and chroma direction are kept and
# chroma magnitude is scaled by
#   g = sqrt(cos^2(p) b0^2 + sin^2(p) b1^2) / 16 + window,   p = d - HUE_LOBE,
# d the YCbCr hue atan2(Cr, Cb) minus bank 0's axis: byte 0 governs the two opposite lobes
# around HUE_LOBE and byte 1 the hues between them. window is a triangle of height
# HUE_WINDOW_GAIN and half-width HUE_WINDOW_WIDTH at HUE_WINDOW_CENTER, whatever the bytes
# (0, 0 keeps only it). test_film_stage_hue.py lists the residuals.
HUE_ENABLE, HUE_BANKS, HUE_BYTES = 0x500, 0x544, 0x55c     # FFF44000 offsets
HUE_ENABLE_BIT = 1 << 12
HUE_LOBE = -41.0
HUE_WINDOW_GAIN, HUE_WINDOW_CENTER, HUE_WINDOW_WIDTH = 0.45, 3.0, 15.0
# The window's height relative to both factory banks: bank 0 alone keeps 1.7 times as much,
# and it scales by (bank 0 width word / 515)^2.5 (first card, natural scene).
HUE_WINDOW_BANK0, HUE_WINDOW_REFERENCE_WIDTH, HUE_WINDOW_POWER = 1.7, 515, 2.5


def hue_stage(still):
    """(axis degrees, window gain, byte 0, byte 1) from FFF44000-relative still
    words, or None when the stage is off."""
    if not still.get(HUE_ENABLE, 0) & HUE_ENABLE_BIT:
        return None
    vector = lambda w: (_signed(w, 10), _signed(w >> 16, 10))      # (Cr, Cb)
    cr, cb = vector(still.get(HUE_BANKS, 0))
    words = still.get(HUE_BYTES, 0)
    b0, b1 = words & 31, words >> 16 & 31
    if not (cr or cb):
        # Bank 1 alone keeps nothing at bytes 0, 0: without an axis, byte 1 applies everywhere.
        # Sepia's form (no axis, width 512, vector 136, -120): its vector is the still's toning().
        return (0.0, 0.0, b1, b1)
    import math
    window = HUE_WINDOW_GAIN*(1 if any(vector(still.get(HUE_BANKS + 12, 0))) else HUE_WINDOW_BANK0)
    window *= ((still.get(HUE_BANKS + 4, 0) & 0x7ff)/HUE_WINDOW_REFERENCE_WIDTH)**HUE_WINDOW_POWER
    return (math.degrees(math.atan2(cr, cb)), window, b0, b1)


def toning(still):
    """((Cb, Cr) in quarter levels, (shadow, highlight) luma ramps) of the still's constant
    chroma toning, from FFF44000-relative still words: the signed 13-bit pair at HUE_BANKS + 8
    (Cr low, Cb high) times its scale at HUE_BANKS + 4 (1024 = 1), and the ramps at HUE_BYTES.
    Sepia sets them (scale 512, Cr 136, Cb -120, ramps 16, 16). The emulator's law (fujimod
    emulator-imaging Film: the pair's meaning measured on the X100T's programs, the fade
    inferred)."""
    pair, scale, ramps = still.get(HUE_BANKS + 8, 0), still.get(HUE_BANKS + 4, 0) & 0xffff, still.get(HUE_BYTES, 0)
    return ((_signed(pair >> 16, 13)*scale >> 10, _signed(pair, 13)*scale >> 10), (ramps & 255, ramps >> 16 & 255))


def hue_gain(stage, cb, cr):
    """Chroma gain of the hue stage for chroma (cb, cr), any common scale."""
    import numpy as np
    axis, window, b0, b1 = stage[:4]
    d = (np.degrees(np.arctan2(cr, cb)) - axis + 180) % 360 - 180
    p = np.radians(d - HUE_LOBE)
    if b0 == b1:
        # cos²(p) + sin²(p) is exactly 1, so equal endpoints have a constant gain.
        # Keep it exact instead of letting trig roundoff move it by one ULP.
        g = np.full_like(p, b0 / 16, dtype=float)
    else:
        g = np.sqrt(np.cos(p)**2*b0*b0 + np.sin(p)**2*b1*b1)/16
    return g + window*np.clip(1 - np.abs(d - HUE_WINDOW_CENTER)/HUE_WINDOW_WIDTH, 0, None)
