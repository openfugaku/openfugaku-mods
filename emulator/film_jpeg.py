"""Measured EXR II JPEG arithmetic.

The camera's JPEG unit (async channel 8) encodes the 8-bit 4:2:2 Y0 Y1 Cb Cr
plane it is given without resampling or filtering. One MCU is two 8x8 luma
blocks and one Cb and one Cr block; the scan uses the ITU-T T.81 Annex K
Huffman tables and a restart interval of 4 MCUs. Quantization tables come
from the caller, in upload order. Firmware-specific
scaling defaults live in firmwares/x70_110/jpeg_quantization.py.

The forward DCT is a fixed-point row-column transform (rows first) with a
Chen-style flowgraph; every rounding below is round-half-up (add half, then
arithmetic shift). `coefficients` reproduces the camera's quantized
coefficients and `stream` its bytes (DHT to EOI) exactly. Only q=1..3 is validated; the
research primitives also permit larger quantizers to investigate mismatches.
"""
import struct

import numpy as np

from .jpeg_codec import ZIGZAG as JPEG_ZIGZAG
from .hardware import UnsupportedDevice

RESTART_INTERVAL = 4


def zigzag():
    """Natural index (row*8 + col) of each standard JPEG zigzag position."""
    return np.asarray(JPEG_ZIGZAG, dtype=np.int64)


def natural(table_zigzag):
    """8x8 natural-order array from a zigzag-order table."""
    out = np.zeros(64, np.int64)
    out[zigzag()] = table_zigzag
    return out.reshape(8, 8)


# ---------------------------------------------------------------- forward DCT

def _c(k):
    return np.cos(k*np.pi/16)


C2 = int(round(np.sqrt(2)*_c(2)*2**14))       # 21407: sqrt2 cos(2pi/16), 14 bits
C6 = int(round(np.sqrt(2)*_c(6)*2**14))       # 8867
SQRT2 = int(round(np.sqrt(2)*2**14))          # 23170
COS = {k: int(round(_c(k)*2**15)) for k in (1, 3, 5, 7)}   # 32138, 27246, 18205, 6393


def _round(x, shift):
    """Round half up: (x + 2^(shift-1)) >> shift."""
    return (x + (1 << (shift - 1))) >> shift


def _odd(a4, a5, a6, a7, shift):
    """Rotations of the odd part: outputs 1, 3, 5, 7."""
    return (_round(a4*COS[7] + a7*COS[1], shift), _round(a6*COS[3] - a5*COS[5], shift),
            _round(a5*COS[3] + a6*COS[5], shift), _round(a7*COS[7] - a4*COS[1], shift))


def row_pass(x):
    """Pass 1 over the last axis: 8 level-shifted pixels -> 8 outputs in
    islow scale (sqrt8 x orthonormal) with 3 fraction bits."""
    e = [x[..., i] + x[..., 7-i] for i in range(4)]
    d = [x[..., i] - x[..., 7-i] for i in range(4)]
    out = [None]*8
    out[0] = (e[0] + e[1] + e[2] + e[3]) << 3
    out[4] = (e[0] + e[3] - e[1] - e[2]) << 3
    p, m = e[0] - e[3], e[1] - e[2]
    out[2] = _round(p*C2 + m*C6, 11)
    out[6] = _round(p*C6 - m*C2, 11)
    a = _round(d[3]*SQRT2, 8)                  # sqrt2 d3, 6 fraction bits
    b = _round(d[0]*SQRT2, 8)
    t1, t2 = (d[1] - d[2]) << 6, (d[1] + d[2]) << 6
    out[1], out[3], out[5], out[7] = _odd(a + t1, a - t1, b - t2, b + t2, 18)
    return np.stack(out, -1)


def column_pass(z):
    """Pass 2 over the last axis: 8 row-pass outputs (3 fraction bits) -> the
    integer DCT coefficients (orthonormal scale, before quantization)."""
    e = [_round(z[..., i] + z[..., 7-i], 1) for i in range(4)]     # 2 fraction bits
    d = [_round(z[..., i] - z[..., 7-i], 1) for i in range(4)]
    t0 = _round(e[0] + e[3], 1)                                    # 1 fraction bit
    t1 = _round(e[1] + e[2], 1)
    out = [None]*8
    out[0] = _round(t0 + t1, 4)
    out[4] = _round(t0 - t1, 4)
    p, m = _round(e[0] - e[3], 1), _round(e[1] - e[2], 1)
    out[2] = _round(p*C2 + m*C6, 18)
    out[6] = _round(p*C6 - m*C2, 18)
    u1, u2 = _round(d[1] - d[2], 2), _round(d[1] + d[2], 2)        # integers
    a = _round(d[3]*SQRT2, 16)
    b = _round(d[0]*SQRT2, 16)
    halves = [_round(v, 1) for v in (a + u1, a - u1, b - u2, b + u2)]
    out[1], out[3], out[5], out[7] = _odd(*halves, 17)
    return np.stack(out, -1)


def fdct(blocks):
    """(..., 8, 8) level-shifted blocks [row][column] -> (..., 8, 8) coefficients [u][v]."""
    z = row_pass(np.asarray(blocks, np.int64))
    return np.swapaxes(column_pass(np.swapaxes(z, -1, -2)), -1, -2)


def quantize(coefficients, table_natural):
    """floor((F + floor(q/2)) / q), the camera's rounding (checked for q <= 3)."""
    q = np.asarray(table_natural, np.int64)
    return np.floor_divide(coefficients + q//2, q)


def blocks(plane):
    """(H, W) uint8 -> (H/8, W/8, 8, 8) level-shifted int64 blocks."""
    h, w = plane.shape
    return plane.reshape(h//8, 8, w//8, 8).transpose(0, 2, 1, 3).astype(np.int64) - 128


def split_plane(raw, width, height, stride):
    """Y0 Y1 Cb Cr bytes -> (Y, Cb, Cr) uint8 planes."""
    a = np.frombuffer(raw, np.uint8, count=stride*height).reshape(height, stride)[:, :2*width]
    a = a.reshape(height, width//2, 4)
    return a[:, :, :2].reshape(height, width), a[:, :, 2].copy(), a[:, :, 3].copy()


def coefficients(y, cb, cr, *, qtable_fifo):
    """Quantized coefficients (block row, block column, 8, 8) for each component."""
    ql = natural(np.frombuffer(qtable_fifo[:64], np.uint8))
    qc = natural(np.frombuffer(qtable_fifo[64:], np.uint8))
    return (quantize(fdct(blocks(y)), ql), quantize(fdct(blocks(cb)), qc),
            quantize(fdct(blocks(cr)), qc))


# ------------------------------------------------------------ entropy coding

# ITU-T T.81 Annex K.3 tables (bits, values), as the camera's DHT carries them.
DC_LUMA = ([0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0], bytes(range(12)))
DC_CHROMA = ([0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0], bytes(range(12)))
AC_LUMA = ([0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d], bytes.fromhex(
    '01020300041105122131410613516107227114328191a1082342b1c11552d1f0'
    '2433627282090a161718191a25262728292a3435363738393a434445464748494a'
    '535455565758595a636465666768696a737475767778797a838485868788898a'
    '92939495969798999aa2a3a4a5a6a7a8a9aab2b3b4b5b6b7b8b9bac2c3c4c5c6'
    'c7c8c9cad2d3d4d5d6d7d8d9dae1e2e3e4e5e6e7e8e9eaf1f2f3f4f5f6f7f8f9fa'))
AC_CHROMA = ([0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77], bytes.fromhex(
    '000102031104052131061241510761711322328108144291a1b1c109233352f0'
    '156272d10a162434e125f11718191a262728292a35363738393a434445464748'
    '494a535455565758595a636465666768696a737475767778797a828384858687'
    '88898a92939495969798999aa2a3a4a5a6a7a8a9aab2b3b4b5b6b7b8b9bac2c3'
    'c4c5c6c7c8c9cad2d3d4d5d6d7d8d9dae2e3e4e5e6e7e8e9eaf2f3f4f5f6f7f8f9fa'))


def _codes(table):
    """(code, length) arrays indexed by symbol (T.81 Annex C)."""
    bits, values = table
    code_of = np.zeros(256, np.int64)
    length_of = np.zeros(256, np.int64)
    code, k = 0, 0
    for length, count in enumerate(bits, 1):
        for _ in range(count):
            code_of[values[k]] = code
            length_of[values[k]] = length
            code += 1
            k += 1
        code <<= 1
    return code_of, length_of


def _size(v):
    """Magnitude category: bit length of |v|."""
    return np.ceil(np.log2(np.abs(v) + 1)).astype(np.int64)


def _amplitude(v, size):
    """T.81 F.1.2.1 extra bits: v for v > 0, v - 1 in `size` bits for v < 0."""
    return np.where(v < 0, v + (1 << size) - 1, v) & ((1 << size) - 1)


def _symbols(zz, dc_table, ac_table, restart, position):
    """Codes of one component: (scan position, rank, code, length, restart index).

    zz: (N, 64) zigzag coefficients in scan order; restart: restart interval of
    each block; position: global block index in the interleaved scan."""
    n = len(zz)
    dc_code, dc_len = _codes(dc_table)
    ac_code, ac_len = _codes(ac_table)
    dc = zz[:, 0]
    prev = np.r_[0, dc[:-1]]
    prev[np.r_[True, restart[1:] != restart[:-1]]] = 0        # predictor reset after RST
    diff = dc - prev
    s = _size(diff)
    blocks_ = [np.arange(n)]
    rank = [np.zeros(n, np.int64)]
    code = [(dc_code[s] << s) | _amplitude(diff, s)]
    length = [dc_len[s] + s]
    b, pos = np.nonzero(zz[:, 1:])
    value = zz[:, 1:][b, pos]
    first = np.r_[True, b[1:] != b[:-1]]
    previous = np.r_[-1, pos[:-1]]
    previous[first] = -1
    run = pos - previous - 1
    zrl = run >> 4
    s = _size(value)
    symbol = ((run & 15) << 4) | s
    blocks_.append(b)
    rank.append(2*(pos + 1))
    code.append((ac_code[symbol] << s) | _amplitude(value, s))
    length.append(ac_len[symbol] + s)
    if zrl.any():                                             # 16-zero runs before a value
        zb = np.repeat(b, zrl)
        blocks_.append(zb)
        rank.append(np.repeat(2*(pos + 1) - 1, zrl))
        code.append(np.full(len(zb), ac_code[0xf0]))
        length.append(np.full(len(zb), ac_len[0xf0]))
    last = np.full(n, -1)
    last[b] = pos                                             # row-major: last write wins
    eob = np.flatnonzero(last < 62)
    blocks_.append(eob)
    rank.append(np.full(len(eob), 200))
    code.append(np.full(len(eob), ac_code[0x00]))
    length.append(np.full(len(eob), ac_len[0x00]))
    block = np.concatenate(blocks_)
    return (position[block], np.concatenate(rank), np.concatenate(code),
            np.concatenate(length), restart[block])


def to_zigzag(blocks_natural):
    """(..., 8, 8) natural order -> (..., 64) zigzag order."""
    flat = blocks_natural.reshape(blocks_natural.shape[:-2] + (64,))
    return flat[..., zigzag()]


def scan(y, cb, cr, restart_interval=RESTART_INTERVAL):
    """Entropy-coded data with RST markers (between SOS and EOI).

    y: (rows, 2*cols, 8, 8), cb, cr: (rows, cols, 8, 8) quantized coefficients."""
    rows, cols = cb.shape[:2]
    mcus = rows*cols
    mcu = np.arange(mcus)
    restart = mcu // restart_interval
    y_zz = to_zigzag(np.asarray(y, np.int64)).reshape(mcus*2, 64)   # Y0, Y1 per MCU
    y_pos = np.stack([4*mcu, 4*mcu + 1], 1).ravel()
    parts = [_symbols(y_zz, DC_LUMA, AC_LUMA, np.repeat(restart, 2), y_pos),
             _symbols(to_zigzag(np.asarray(cb, np.int64)).reshape(mcus, 64), DC_CHROMA, AC_CHROMA,
                      restart, 4*mcu + 2),
             _symbols(to_zigzag(np.asarray(cr, np.int64)).reshape(mcus, 64), DC_CHROMA, AC_CHROMA,
                      restart, 4*mcu + 3)]
    position, rank, code, length, segment = (np.concatenate([p[i] for p in parts]) for i in range(5))
    segments = int(restart[-1]) + 1
    # Each restart interval ends with 1 bits up to the byte boundary: append them as codes.
    bits_in = np.bincount(segment, weights=length, minlength=segments).astype(np.int64)
    pad = (-bits_in) & 7
    has_pad = np.flatnonzero(pad)
    last = 4*(np.minimum((np.arange(segments) + 1)*restart_interval, mcus) - 1) + 3
    position = np.r_[position, last[has_pad]]
    rank = np.r_[rank, np.full(len(has_pad), 255)]
    code = np.r_[code, (1 << pad[has_pad]) - 1]
    length = np.r_[length, pad[has_pad]]
    order = np.argsort(position*256 + rank, kind='stable')
    code, length = code[order], length[order]
    # Codes are at most 27 bits: OR each into the 64-bit window of 32-bit words it starts in.
    start = np.cumsum(length) - length
    word, offset = start >> 5, start & 31
    window = code.astype(np.uint64) << (64 - offset - length).astype(np.uint64)
    total = int(start[-1] + length[-1])
    nwords = (total + 31)//32 + 1
    high = np.bincount(word, weights=(window >> np.uint64(32)).astype(np.float64), minlength=nwords)
    low = np.bincount(word + 1, weights=(window & np.uint64(0xffffffff)).astype(np.float64), minlength=nwords)
    words = (high.astype(np.uint64) | low.astype(np.uint64)).astype('>u4')
    data = np.frombuffer(words.tobytes(), np.uint8)[:total//8]
    seg_start = np.r_[0, np.cumsum(bits_in + pad)[:-1]]
    stuff = np.flatnonzero(data == 0xff) + 1                   # 0xff -> 0xff 0x00
    boundary = (seg_start[1:] >> 3)
    marker = 0xd0 + (np.arange(segments - 1) % 8)
    at = np.concatenate([stuff, np.repeat(boundary, 2)])
    values = np.concatenate([np.zeros(len(stuff), np.uint8),
                             np.stack([np.full(segments - 1, 0xff), marker], 1).ravel().astype(np.uint8)])
    order = np.argsort(at, kind='stable')
    return np.insert(data, at[order], values[order]).tobytes()


def headers_from_tables(luma, chroma, *, width, height, restart_interval):
    """Hardware stream headers from uploaded tables; no firmware data lookup."""
    def dht(tc, th, table):
        bits, values = table
        return bytes([tc << 4 | th]) + bytes(bits) + bytes(values)
    body = dht(0, 0, DC_LUMA) + dht(1, 0, AC_LUMA) + dht(0, 1, DC_CHROMA) + dht(1, 1, AC_CHROMA)
    out = b'\xff\xc4' + struct.pack('>H', len(body) + 2) + body
    q = b'\x00' + luma + b'\x01' + chroma
    out += b'\xff\xdb' + struct.pack('>H', len(q) + 2) + q
    out += b'\xff\xdd' + struct.pack('>HH', 4, restart_interval)
    sof = struct.pack('>BHHB', 8, height, width, 3) + bytes([1, 0x21, 0, 2, 0x11, 1, 3, 0x11, 1])
    out += b'\xff\xc0' + struct.pack('>H', len(sof) + 2) + sof
    sos = bytes([3, 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0])
    out += b'\xff\xda' + struct.pack('>H', len(sos) + 2) + sos
    return out


def stream(y, cb, cr, *, qtable_fifo):
    """The unit's output from DHT to EOI for quantized coefficients."""
    return (headers_from_tables(qtable_fifo[:64], qtable_fifo[64:],
        width=cb.shape[1]*16, height=cb.shape[0]*8, restart_interval=4)
        + scan(y, cb, cr) + b'\xff\xd9')


def encode(plane_bytes, *, width, height, stride, qtable_fifo):
    """Y0 Y1 Cb Cr plane -> the unit's JPEG stream (DHT to EOI).

    The saved file is SOI + APP1 (EXIF) + APP2 (FPXR) + this stream."""
    y, cb, cr = split_plane(plane_bytes, width, height, stride)
    return stream(*coefficients(y, cb, cr, qtable_fifo=qtable_fifo), qtable_fifo=qtable_fifo)


def encode_packed(plane_bytes, *, width, height, qtable_fifo):
    """Measured memory-input Fine class, using only pixels and uploaded tables.

    Full MCUs, packed 4:2:2 and DRI=4 are the observed class. Quantization
    is reproduced only for q=1..3. Existing Normal captures have unresolved
    luma rounding differences; streaming input needs separate evidence.
    Return DHT..EOI, excluding reserved bytes.
    """
    if (type(width) is not int or type(height) is not int
            or not 16 <= width <= 65535 or width % 16
            or not 8 <= height <= 65535 or height % 8 or width*height > 32_000_000
            or type(plane_bytes) is not bytes or len(plane_bytes) != width*height*2
            or type(qtable_fifo) is not bytes or len(qtable_fifo) != 128
            or any(not 1 <= q <= 3 for q in qtable_fifo)):
        raise UnsupportedDevice('JPEG memory input exceeds the measured packed422/q1..3 class')
    return encode(plane_bytes, width=width, height=height, stride=width*2, qtable_fifo=qtable_fifo)
