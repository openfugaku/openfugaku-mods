"""Independent NumPy model of lib/halation's integer pipeline.

Tables (``tables``) are rebuilt here from the same definitions in floating
point; ``check_tables`` compares them with the compiled ones within one unit
(the C uses integer log2/exp2 for the two power functions). Everything after
the tables (``process``) is exact integer arithmetic, so compiled pixels
must equal the model's for the same tables.
"""
from dataclasses import dataclass, astuple, fields
import numpy as np

# Linear-light basis colors (R, G, B), unit luminance after normalization:
# the halo core is orange, the outer halo red (film's red layer sits nearest
# the base, so red scatters furthest).
CORE_COLOR = (256, 108, 26)   # Q8
RED_COLOR = (256, 26, 0)
RED_CORE_COLOR = (256, 26, 0)
RED_OUTER_COLOR = (256, 0, 0)
STRENGTHS = ("OFF", "WEAK", "MEDIUM", "STRONG", "ULTRA")
COLORS = ("WARM", "NEUTRAL", "RED")
GAINS = ((0, 58, 96, 160, 256), (0, 29, 48, 80, 128), (0, 58, 96, 160, 256))
TINTS = (1, 0, 2)
SIZES = ("REALISTIC", "MEDIUM", "LARGE")
SPREADS = (80, 144, 256)    # Q8 glow size per SIZE
LARGE = 2
TINT_STEPS = 64


@dataclass
class Config:
    """Mirrors struct x70_halo_config (19 words)."""
    threshold: int = 244      # luma where highlight excess starts (reaches 1 at 255)
    pool: int = 90            # source pooling exponent, Q8 (90/256 = 0.35)
    ring: int = 8             # surround radius, cells: the darkest area within it
    surround_dark: int = 30   # surround brightness (linear, Q8) with full weight
    surround_bright: int = 110  # surround brightness with no weight
    core_radius: int = 1      # box radii, cells; four passes each
    halo_radius: int = 5
    red_radius: int = 7
    core_weight: int = 150    # Q8 light per unit source
    halo_weight: int = 110
    red_weight: int = 150
    gain: int = 0             # Q8 strength
    floor: int = 131          # Q16 soft-knee scale
    tint: int = 1             # 0 NEUTRAL, 1 WARM, 2 RED
    reduction: int = 16
    dark_radius: int = 3      # box radius of the area brightness, cells
    scale: int = 0            # spread scale, Q8 (0: 256): radii times scale / 256, the spreads fractional
    spread: int = 0           # glow size, Q8 (0: 256): the three spreads only, times spread / 256
    min_code: int = 0         # light codes below it become 0 (X30 halation: 5)
    half: int = 0             # 1: one light code per 2 x 2 block, its top left pixel's (X30 HALATION SPEED FAST)

    def words(self):
        return astuple(self)


def setting(strength, color, size, width):
    """Independent user-setting reference (gain is Q8)."""
    reduction = 4
    while reduction < 64 and width > 360*reduction:
        reduction *= 2
    return Config(gain=GAINS[color][strength], tint=TINTS[color], reduction=reduction, spread=SPREADS[size])


CONFIG_WORDS = len(fields(Config))


def srgb_linear(v):
    v = np.asarray(v, dtype=float)
    return np.where(v <= 0.04045, v/12.92, ((v+0.055)/1.055)**2.4)


def tables(c, linear=None):
    """Prepared tables (struct x70_halo_tables) except those derived below.

    `linear` and `pool` are floating-point definitions (the C computes them
    with integer log2/exp2, within one unit); the rest is exact integer
    arithmetic from `linear`, so pass the compiled `linear` to match it."""
    if linear is None:
        linear = np.round(65535*srgb_linear(np.arange(511)/510)).astype(np.int64)   # half codes, Q16
    linear = np.asarray(linear, dtype=np.int64)
    span = 255-c.threshold
    e = np.clip(np.arange(256)-c.threshold, 0, None)
    excess = (e*e*255+span*span//2)//(span*span)
    lin8 = (linear[0:511:2]*255+32767)//65535
    pool = np.round(65535*(np.arange(256)/255)**(c.pool/256)).astype(np.int64)
    s0, s1 = c.surround_dark, c.surround_bright
    d = s1-s0
    i = np.arange(256)
    n = np.where(i >= s1, 0, np.where(i <= s0, d, s1-i))
    weight = (n*n*65535+d*d//2)//(d*d)
    return dict(linear=linear, extract=excess << 16 | lin8, pool=pool, weight=weight)


def encode(linear, v):
    """Nearest 8-bit code of Q16 linear value(s) v: codes whose lower midpoint is <= v."""
    mids = linear[1:510:2]                                   # code c-0.5 for c = 1..255
    return np.searchsorted(mids, np.asarray(v, dtype=np.int64), side='right')


def trunc_div(a, b):
    """C integer division (toward zero)."""
    q = abs(a)//abs(b)
    return q if (a >= 0) == (b > 0) else -q


def derived(linear, c):
    """Tables derived from the linear table by integer operations only."""
    b = np.arange(256)
    light = linear[2*b]                                      # every light code
    add = np.empty((256, 256), dtype=np.int64)
    for y in range(256):
        add[y] = encode(linear, linear[2*y]+light)-y
    add = np.clip(add, 0, 255)
    tint = np.zeros((TINT_STEPS+1, 2), dtype=np.int64)
    if c.tint:
        core, outer = (RED_CORE_COLOR, RED_OUTER_COLOR) if c.tint == 2 else (CORE_COLOR, RED_COLOR)
        for t in range(TINT_STEPS+1):
            rgb = [(TINT_STEPS-t)*a+t*b for a, b in zip(core, outer)]
            lum = (2126*rgb[0]+7152*rgb[1]+722*rgb[2]+5000)//10000
            r, g, bl = (int(encode(linear, (16384*v+lum//2)//lum)) for v in rgb)
            yg = (19595*r+38470*g+7471*bl+32768) >> 16
            tint[t] = (trunc_div((bl-yg)*145, yg), trunc_div((r-yg)*183, yg))
    return add, tint


def box(plane, radius, divisor_q15):
    out = plane
    for axis in (1, 0):
        p = np.pad(out, [(radius+1, radius) if a == axis else (0, 0) for a in range(2)])
        s = np.cumsum(p, axis=axis)
        n = out.shape[axis]
        hi = s[(slice(None),)*axis+(slice(2*radius+1, 2*radius+1+n),)]
        lo = s[(slice(None),)*axis+(slice(0, n),)]
        out = np.minimum(65535, ((hi-lo)*divisor_q15+16384) >> 15)
    return out


def spread(plane, radius, passes=4):
    d = (32768+(2*radius+1)//2)//(2*radius+1)
    for _ in range(passes):
        plane = box(plane, radius, d)
    return plane


def box_fraction(plane, q8):
    """Zero-padded box of radius q8/256 (f = q8 % 256 > 0): inner taps 256, the next two f."""
    r, f = q8 >> 8, q8 & 255
    divisor = 256*(2*r+1)+2*f
    m = ((1 << 31)+divisor//2)//divisor
    out = plane.astype(np.int64)
    for axis in (1, 0):
        n = out.shape[axis]
        p = np.pad(out, [(r+2, r+1) if a == axis else (0, 0) for a in range(2)])
        s = np.cumsum(p, axis=axis)
        take = lambda a, b: s[(slice(None),)*axis+(slice(a, b),)]
        inner = take(2*r+2, 2*r+2+n)-take(1, 1+n)
        edge = lambda k: p[(slice(None),)*axis+(slice(k, k+n),)]
        ends = edge(1)+edge(2*r+3)                       # taps x-r-1 and x+r+1
        out = np.minimum(65535, ((inner*256+f*ends)*m+(1 << 30)) >> 31)
    return out


def box_q8(plane, q8, passes=1):
    for _ in range(passes):
        if q8 & 255:
            plane = box_fraction(plane, q8)
        else:
            r = q8 >> 8
            plane = box(plane, r, (32768+(2*r+1)//2)//(2*r+1))
    return plane


def spread_q8(radius, scale, spread):
    v = radius*scale
    if spread:
        v = (v*spread+128) >> 8
    return max(1, v)


def scaled_cells(radius, scale):
    return max(1, (radius*scale+128) >> 8)


def reciprocal(n):
    return (65536+n//2)//n


def mask(y, c, t, chroma=None, stage=4):
    """Cell light: h (8-bit encoded light luminance) | tint << 8, and debug planes."""
    h, w = y.shape
    r = c.reduction
    mw, mh = (w+r-1)//r, (h+r-1)//r
    rows = y[::2].astype(np.int64)                           # even rows only
    entry = t['extract'][rows]
    ext, lin = entry >> 16, entry & 0xffff
    if chroma is not None and stage >= 3:
        distance = np.abs(chroma[::2].astype(np.int64)-128).max(axis=2)
        weight = np.maximum(64, 256-2*distance).repeat(2, axis=1)
        ext = (ext*weight) >> 8
    def cells(v):
        pad = np.zeros(((mh*r+1)//2, mw*r), dtype=np.int64)
        pad[:v.shape[0], :w] = v
        return pad.reshape(mh, r//2, mw, r).sum(axis=(1, 3))
    count = cells(np.ones_like(ext))
    sum_e, sum_b = cells(ext), cells(lin)
    e16 = (sum_e << 8)//count
    b16 = (sum_b << 8)//count
    source = t['pool'][e16 >> 8]
    b8 = b16 >> 8
    # Area brightness: in-frame mean of B8 over a (2D+1)^2 box; surround:
    # the darkest area within R cells, in frame.
    scale = c.scale or 256
    D, R = scaled_cells(c.dark_radius, scale), scaled_cells(c.ring, scale)
    def valid_sum(v, axis):
        p = np.pad(v, [(D+1, D) if a == axis else (0, 0) for a in range(2)])
        s = np.cumsum(p, axis=axis); n = v.shape[axis]
        sl = lambda a, b: (slice(None),)*axis+(slice(a, b),)
        return s[sl(2*D+1, 2*D+1+n)]-s[sl(0, n)]
    cx = valid_sum(np.ones((1, mw), dtype=np.int64), 1)[0]
    cy = valid_sum(np.ones((mh, 1), dtype=np.int64), 0)[:, 0]
    rx = np.array([reciprocal(int(n)) for n in cx]); ry = np.array([reciprocal(int(n)) for n in cy])
    hm = (valid_sum(b8, 1)*rx[None, :]) >> 8                 # Q8 extra bits
    area = np.minimum((valid_sum(hm, 0)*ry[:, None]) >> 24, 255)
    def window_min(v, axis):
        n = v.shape[axis]
        p = np.pad(v, [(R, R) if a == axis else (0, 0) for a in range(2)], mode='edge')
        return np.min([p[(slice(None),)*axis+(slice(k, k+n),)] for k in range(2*R+1)], axis=0)
    surround = window_min(window_min(area, 1), 0)
    weight = t['weight'][np.minimum(surround, 255)]
    q = (source*weight+32768) >> 16
    if stage >= 4:
        q = box_q8(q, scale)
    passes = 4 if stage >= 1 else 3
    core, halo, red = (box_q8(q, spread_q8(radius, scale, c.spread), passes)
                       for radius in (c.core_radius, c.halo_radius, c.red_radius))
    cp = (core*c.core_weight) >> 8
    hp = (halo*c.halo_weight+red*c.red_weight) >> 8
    if stage >= 2:
        hp = hp*512//(hp+512)
    total = cp+hp
    raw = (total*c.gain) >> 8
    ly = np.minimum(raw*raw//np.maximum(raw+c.floor, 1), 65535) if stage else np.clip(raw-c.floor, 0, 65535)
    hcode = encode(t['linear'], ly)
    hcode = np.where(hcode < c.min_code, 0, hcode)
    tint = np.where(hcode > 0, (hp*TINT_STEPS+total//2)//np.maximum(total, 1), 0)   # no light, no tint
    light = hcode | tint << 8
    return light, dict(e16=e16, b8=b8, area=area, surround=surround, weight=weight, q=q, core=core, halo=halo, red=red, broad=hp, linear_glow=ly)


def spline_weights(r):
    """Cubic B-spline Q8 weights of the four cells around offset i + 0.5 of r (halation.c spline_weights)."""
    u = (2*np.arange(r, dtype=np.int64)+1)*32768//r
    v = 65536-u
    u2, v2 = (u*u) >> 16, (v*v) >> 16
    u3, v3 = (u2*u) >> 16, (v2*v) >> 16
    a = (v3*256+196608)//393216
    d = (u3*256+196608)//393216
    b = ((3*u3+4*65536-6*u2)*256+196608)//393216
    return np.stack([a, b, 256-a-b-d, d], 1)


def walk_constants(r, scale):
    """halation.c constants: u0 = 1/(2r), du = 1/r; f0 from D, C, B, A; the first difference from C, B, A;
    the second from B, A; the third from A: n / (48 r^3) 2^scale, rounded."""
    nums = (8*r**3, 4*r*r, 2*r, 1, 8*r*r, 16*r, 26, 16*r, 72, 48)
    d = 48*r**3
    return [((n << scale)+d//2)//d for n in nums]


def walk_start(k, v0, v1, v2, v3, shift=23):
    a, b, c, e = v3-v0+3*(v1-v2), 3*(v0-2*v1+v2), 3*(v2-v0), v0+4*v1+v2
    half = 1 << (shift-1)
    return [(e*k[0]+c*k[1]+b*k[2]+a*k[3]+half) >> shift, (c*k[4]+b*k[5]+a*k[6]+half) >> shift,
            (b*k[7]+a*k[8]+half) >> shift, (a*k[9]+half) >> shift]


def walk_at(d, n):
    """The walk after n steps (v += d1; d1 += d2; d2 += d3): Newton's forward form."""
    return d[0]+n*d[1]+(n*(n-1)//2)*d[2]+(n*(n-1)*(n-2)//6)*d[3]


def composite(packed, light, c, add, tint, stage=4):
    """Light per pixel from the cell centers (cubic B-spline: Q8 row weights, a forward-differenced cubic
    along the row; half, the X30's FAST look before the B-spline: smoothstep between the 2 x 2 cells around
    each tile; stage < 4: bilinear), added through the add/tint tables."""
    h, pairs, _ = packed.shape
    w = pairs*2
    r = c.reduction
    mh, mw = light.shape
    light = light.astype(np.int64)
    hc, tc = light & 255, light >> 8
    kb, kr = tint[tc, 0], tint[tc, 1]
    out = packed.astype(np.int64).copy()
    yv = out[:, :, :2].reshape(h, w)
    xx, yy = np.meshgrid(np.arange(w, dtype=np.uint64), np.arange(h, dtype=np.uint64))
    noise = ((xx*0x1f123bb5) ^ (yy*0x5f356495)) & 0xffffffff
    noise ^= noise >> 16
    if stage < 4 or c.half:
        def axis(n, m):
            x = np.arange(n)
            ti = np.floor_divide(x-r//2, r)                   # tile index, -1..m-1
            f = (2*(x-(ti*r+r//2))+1)*128//r
            if stage >= 4:
                f = (f*f*(768-2*f)+32768) >> 16               # smoothstep (halation.c smooth_weights)
            return np.clip(ti, 0, m-1), np.clip(ti+1, 0, m-1), f
        x0, x1, wx = axis(w, mw)
        y0, y1, wy = axis(h, mh)
        def interp(p):
            top = p[y0][:, x0]*(256-wy)[:, None]+p[y1][:, x0]*wy[:, None]
            bottom = p[y0][:, x1]*(256-wy)[:, None]+p[y1][:, x1]*wy[:, None]
            return top*(256-wx)[None, :]+bottom*wx[None, :]
        hp = (interp(hc)+((noise.astype(np.int64) & 65535) if stage >= 4 else 32768)) >> 16
        kbp = (interp(kb)[:, 0::2]+(1 << 15)) >> 16
        krp = (interp(kr)[:, 0::2]+(1 << 15)) >> 16
    else:
        # Tile (ti, tj) holds pixel rows ti r - r/2 .. and columns tj r - r/2 .., cells ti-2..ti+1, tj-2..tj+1.
        y, x = np.arange(h), np.arange(w)
        ti, tj = np.floor_divide(y+r//2, r), np.floor_divide(x+r//2, r)
        a, b = y-(ti*r-r//2), x-(tj*r-r//2)
        w0 = [int(v) for v in spline_weights(r)[0]]
        L = r.bit_length()-1
        carry = (0, L-1, 2*L-2, 3*L-4)
        T, J = np.arange(mh+1), np.arange(mw+1)
        rows = [np.clip(T-2+i, 0, mh-1) for i in range(5)]
        cols = [np.clip(J-2+m, 0, mw-1) for m in range(5)]
        across, down = walk_constants(r, 31), walk_constants(r, 23)
        # Luma: each cell row's walk along it; each difference walked down the tile (carried << carry[k]).
        hrow = [walk_start(across, *(hc[rows[i]][:, cols[m]] << 8 for m in range(4)), shift=16) for i in range(4)]
        vert = [walk_start(down, *(hrow[i][k] << carry[k] for i in range(4))) for k in range(4)]
        start = [walk_at([q[ti][:, tj] for q in vert[k]], a[:, None]) >> carry[k] for k in range(4)]
        hp = np.clip(((walk_at(start, b[None, :]) >> 7)+(noise.astype(np.int64) & 65535)) >> 16, 0, 255)
        # Color: the spline's at the tile's corners (Q16), bilinear by stepped starts and per-pair steps.
        step = 65536//r
        e = slice(0, None, 2)
        def chroma(p):
            edge = [[sum(p[rows[i]][:, cols[m+n]]*w0[m] for m in range(4)) for n in (0, 1)] for i in range(5)]
            corner = [[sum(edge[below+i][n]*w0[i] for i in range(4)) for n in (0, 1)] for below in (0, 1)]
            k0, s0 = corner[0][0], ((corner[0][1]-corner[0][0])*step) >> 15
            dk = ((corner[1][0]-corner[0][0])*step) >> 16
            ds = (((((corner[1][1]-corner[1][0])*step) >> 15)-s0)*step) >> 16
            kk = (k0[ti][:, tj]+a[:, None]*dk[ti][:, tj])[:, e]
            ss = (s0[ti][:, tj]+a[:, None]*ds[ti][:, tj])[:, e]
            return (kk+(b[None, e]//2)*ss+32768) >> 16
        kbp, krp = chroma(kb), chroma(kr)
        lit = sum(hc[rows[i]][:, cols[m]] for i in range(4) for m in range(4)) > 0
        hp = np.where(lit[ti][:, tj], hp, 0)
    if c.half:
        # One light value per 2 x 2 block: its top left pixel's (weights and dither), each pixel's own Y.
        hp = hp[np.arange(h) & ~1][:, np.arange(w) & ~1]
    dy = add[yv, hp]
    out[:, :, :2] = (yv+dy).reshape(h, pairs, 2)
    s = dy[:, 0::2]+dy[:, 1::2]
    out[:, :, 2] = np.clip(out[:, :, 2]+((s*kbp+256) >> 9), 0, 255)
    out[:, :, 3] = np.clip(out[:, :, 3]+((s*krp+256) >> 9), 0, 255)
    return out.astype(np.uint8)


def process(packed, c, t=None, add_tint=None, stage=4):
    t = tables(c) if t is None else t
    add, tint = derived(t['linear'], c) if add_tint is None else add_tint
    if c.gain == 0:
        return packed.copy(), None
    y = packed[:, :, :2].reshape(packed.shape[0], -1)
    light, debug = mask(y, c, t, packed[:, :, 2:], stage)
    return composite(packed, light, c, add, tint, stage), dict(debug, light=light)


def check_tables(compiled, c):
    """Float-defined tables within one unit; integer-defined ones exact."""
    reference = tables(c)
    for name in ('linear', 'pool'):
        d = np.abs(compiled[name].astype(np.int64)-reference[name])
        assert d.max() <= 1, (name, int(d.max()), int(d.argmax()))
    exact = tables(c, compiled['linear'])
    for name in ('extract', 'weight'):
        assert np.array_equal(compiled[name], exact[name]), name
    add, tint = derived(compiled['linear'], c)
    assert np.array_equal(compiled['add'], add) and np.array_equal(compiled['tint'], tint)
