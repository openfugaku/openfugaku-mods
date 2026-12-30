/* Light leaks and the expired look: see x70_light_leaks.h. Integer only. */
#include "x70_light_leaks.h"
#include "fm_color.h"

typedef unsigned int u32;
typedef int s32;

#define EINVAL_RESULT (-22)
#define CELL X70_LEAK_CELL

/* ---- Random numbers: a seeded xorshift, mixed first so adjacent seeds differ. ---- */

struct rng { u32 state; };

static u32 mix32(u32 x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

static u32 next(struct rng *r)
{
    u32 x = r->state;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return r->state = x;
}

/* Uniform in lo..hi inclusive (the modulo bias of a 32-bit draw over a small range is negligible). */
static u32 between(struct rng *r, u32 lo, u32 hi)
{
    return lo + (next(r) >> 8) % (hi - lo + 1);
}

/* ---- Light colors ---- */

struct rgb { unsigned char r, g, b; };

static const struct rgb wheel[6] = {
    {255, 205, 70},     /* yellow */
    {255, 125, 25},     /* orange */
    {235, 35, 35},      /* red */
    {220, 40, 150},     /* magenta */
    {110, 50, 225},     /* violet */
    {40, 170, 225},     /* cyan */
};
static const struct rgb deep_red[3] = {{255, 90, 40}, {235, 30, 30}, {165, 15, 35}};

static void ycc(const struct rgb *c, short out[3])
{
    struct fm_color_ycbcr8 color = fm_color_rgb_to_ycbcr601(c->r, c->g, c->b);
    out[0] = (short)color.y;
    out[1] = (short)(color.cb - 128);
    out[2] = (short)(color.cr - 128);
}

static void ramp(struct x70_leak_blob *blob, const struct rgb *a, const struct rgb *b, const struct rgb *c)
{
    ycc(a, blob->ramp[0]); ycc(b, blob->ramp[1]); ycc(c, blob->ramp[2]);
}

/* ---- The plan ---- */

static void draw_blob(struct x70_leak_blob *blob, struct rng *r, u32 level, u32 color)
{
    /* Anchor: one of the four edges or four corners, with the center a little
     * outside the frame. Across-edge radii are small (a band), along-edge ones
     * large; corners are round. Inverse radii are drawn directly (Q8 of 1/fraction). */
    u32 side = between(r, 0, 7), outside = between(r, 0, 300), along = between(r, 300, 3800);
    u32 across = between(r, 560, 2100), long_axis = between(r, 300, 900);
    u32 corner = between(r, 560, 1300);
    s32 x, y;
    u32 ix, iy;
    switch (side) {
    case 0: x = -(s32)outside; y = (s32)along; ix = across; iy = long_axis; break;
    case 1: x = 4096 + (s32)outside; y = (s32)along; ix = across; iy = long_axis; break;
    case 2: x = (s32)along; y = -(s32)outside; ix = long_axis; iy = across; break;
    case 3: x = (s32)along; y = 4096 + (s32)outside; ix = long_axis; iy = across; break;
    default:
        x = (side & 1) ? 4096 + (s32)outside : -(s32)outside;
        y = (side & 2) ? 4096 + (s32)outside : -(s32)outside;
        ix = corner; iy = between(r, 560, 1300);
        break;
    }
    blob->center_x = x; blob->center_y = y;
    blob->inverse_x = ix; blob->inverse_y = iy;
    blob->strength = level == X70_LEAK_LOW ? between(r, 85, 155) : level == X70_LEAK_MID ? between(r, 135, 205)
                                                                                         : between(r, 190, 256);
    blob->cos = blob->sin = 0;
    blob->plateau = blob->kind = 0;
    if (color == X70_LEAK_RED) {
        ramp(blob, &deep_red[0], &deep_red[1], &deep_red[2]);
    } else if (color == X70_LEAK_RAINBOW) {
        u32 k = between(r, 0, 3);
        ramp(blob, &wheel[k], &wheel[k + 1], &wheel[k + 2]);
    } else if (between(r, 0, 2) == 0) {
        ramp(blob, &wheel[1], &wheel[2], &deep_red[2]);          /* orange to red */
    } else {
        ramp(blob, &wheel[0], &wheel[1], &wheel[2]);             /* yellow to orange to red */
    }
}

static u32 clamp_u8(s32 v) { return v < 0 ? 0 : v > 255 ? 255 : (u32)v; }

/* The expired look: lifted blacks, flatter contrast, a little desaturation
 * and a small cast, all monotone maps. */
static void draw_expired(struct x70_leak_plan *plan, struct rng *r)
{
    /* Casts: yellow-green, magenta, cyan, warm, as (Cb, Cr) directions. */
    static const signed char cast[6][2] = {{-1, 1}, {1, 1}, {1, -1}, {-1, -1}, {0, 1}, {1, 0}};
    u32 lift = between(r, 3, X70_LEAK_EXPIRED_LIFT_MAX);
    u32 contrast = between(r, 232, 252);                     /* Q8 slope about mid-gray */
    u32 saturation = between(r, X70_LEAK_EXPIRED_SAT_MIN, 240);
    u32 magnitude = between(r, 2, X70_LEAK_EXPIRED_CAST_MAX);
    u32 which = between(r, 0, 5), i;
    s32 cb = cast[which][0] * (s32)magnitude, cr = cast[which][1] * (s32)magnitude;
    u32 span = 255 - lift - lift / 3;                        /* black to `lift`, white to 255 - lift / 3 */
    plan->lift = lift;
    plan->saturation = saturation;
    plan->cast_cb = cb;
    plan->cast_cr = cr;
    for (i = 0; i < 256; ++i) {
        s32 base = (s32)lift + (s32)((i * span + 127) / 255);
        plan->luma[i] = (unsigned char)clamp_u8(128 + (((base - 128) * (s32)contrast) >> 8));
        plan->cb[i] = (unsigned char)clamp_u8(128 + ((((s32)i - 128) * (s32)saturation) >> 8) + cb);
        plan->cr[i] = (unsigned char)clamp_u8(128 + ((((s32)i - 128) * (s32)saturation) >> 8) + cr);
    }
}

static void identity(struct x70_leak_plan *plan)
{
    u32 i;
    for (i = 0; i < 256; ++i)
        plan->luma[i] = plan->cb[i] = plan->cr[i] = (unsigned char)i;
    plan->lift = 0; plan->saturation = 256; plan->cast_cb = plan->cast_cr = 0;
}

void x70_leak_plan_draw(struct x70_leak_plan *plan, u32 seed, u32 level, u32 color, u32 expired)
{
    struct rng r;
    u32 i, roll, n;
    plan->level = level < X70_LEAK_LEVELS ? level : X70_LEAK_OFF;
    plan->color = color < X70_LEAK_COLORS ? color : X70_LEAK_WARM;
    plan->expired = expired ? 1 : 0;
    plan->blobs = 0;
    plan->random = 0;
    plan->aspect = 0;
    r.state = mix32(seed ^ 0x6c657a6bu) | 1;
    identity(plan);
    if (plan->level != X70_LEAK_OFF) {
        /* One frame in six has no leak. LOW (and MID) leaks come one or two at a time, HIGH ones one to three. */
        if (between(&r, 0, 5)) {
            roll = between(&r, 0, 99);
            n = plan->level != X70_LEAK_HIGH ? (roll < 70 ? 1 : 2) : (roll < 30 ? 1 : roll < 80 ? 2 : 3);
            for (i = 0; i < n; ++i)
                draw_blob(&plan->blob[i], &r, plan->level, plan->color);
            plan->blobs = n;
        }
    }
    if (plan->expired)
        draw_expired(plan, &r);
}

/* ---- The random model (RANDOM ON) ---- */

/* Drawing a plan runs once per shot (a few thousand instructions): small code over speed. */
#if defined(__GNUC__) && !defined(__clang__)
#define DRAW_CODE __attribute__((optimize("Os"), noinline))
#else
#define DRAW_CODE __attribute__((noinline))
#endif

/* sin of whole degrees 0..90, Q12. */
static const short sine_table[91] = {
    0, 71, 143, 214, 286, 357, 428, 499, 570, 641, 711, 782, 852, 921, 991, 1060, 1129, 1198, 1266, 1334,
    1401, 1468, 1534, 1600, 1666, 1731, 1796, 1860, 1923, 1986, 2048, 2110, 2171, 2231, 2290, 2349, 2408,
    2465, 2522, 2578, 2633, 2687, 2741, 2793, 2845, 2896, 2946, 2996, 3044, 3091, 3138, 3183, 3228, 3271,
    3314, 3355, 3396, 3435, 3474, 3511, 3547, 3582, 3617, 3650, 3681, 3712, 3742, 3770, 3798, 3824, 3849,
    3873, 3896, 3917, 3937, 3956, 3974, 3991, 4006, 4021, 4034, 4046, 4056, 4065, 4074, 4080, 4086, 4090,
    4094, 4095, 4096,
};

DRAW_CODE static s32 sine(s32 degrees)
{
    degrees %= 360;
    if (degrees < 0) degrees += 360;
    if (degrees <= 90) return sine_table[degrees];
    if (degrees <= 180) return sine_table[180 - degrees];
    if (degrees <= 270) return -sine_table[degrees - 180];
    return -sine_table[360 - degrees];
}

DRAW_CODE static u32 isqrt(u32 v)
{
    u32 root = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= root + bit) { v -= root + bit; root = (root >> 1) + bit; }
        else root >>= 1;
        bit >>= 2;
    }
    return root;
}

/* A thousandth-step draw lo..hi (thousandths) of `unit` (Q12). */
DRAW_CODE static s32 part(struct rng *r, s32 unit, s32 lo, s32 hi)
{
    return unit * ((s32)between(r, 0, (u32)(hi - lo)) + lo) / 1000;
}

/* The chosen COLOR's ramp with its chroma turned by a few degrees, its
 * saturation scaled 0.85-1.2 and, on a strong leak, a whiter core. */
DRAW_CODE static void random_ramp(struct x70_leak_blob *blob, struct rng *r, u32 color, u32 strength)
{
    const struct rgb *stops[3];
    s32 jitter, turn, c, s, gain, white, i;
    u32 w;
    if (color == X70_LEAK_RED) {
        stops[0] = &deep_red[0]; stops[1] = &deep_red[1]; stops[2] = &deep_red[2]; jitter = 10;
    } else if (color == X70_LEAK_RAINBOW) {
        u32 k = between(r, 0, 3);
        stops[0] = &wheel[k]; stops[1] = &wheel[k + 1]; stops[2] = &wheel[k + 2]; jitter = 25;
    } else if (between(r, 0, 2) == 0) {
        stops[0] = &wheel[1]; stops[1] = &wheel[2]; stops[2] = &deep_red[2]; jitter = 18;
    } else {
        stops[0] = &wheel[0]; stops[1] = &wheel[1]; stops[2] = &wheel[2]; jitter = 18;
    }
    turn = (s32)between(r, 0, (u32)(2 * jitter)) - jitter;
    c = sine(90 - turn); s = sine(turn);
    gain = (s32)between(r, 218, 307);                          /* Q8 */
    w = between(r, 0, 255);
    white = (s32)((((w * w) >> 8) * 102 >> 8) * strength >> 8);  /* Q8, <= 0.4 on the strongest leaks */
    for (i = 0; i < 3; ++i) {
        short v[3];
        s32 cb, cr;
        ycc(stops[i], v);
        cb = (v[1] * c - v[2] * s) / 4096 * gain / 256;
        cr = (v[1] * s + v[2] * c) / 4096 * gain / 256;
        if (i == 0) {
            v[0] = (short)(v[0] + (255 - v[0]) * white / 256);
            cb = cb * (256 - white) / 256;
            cr = cr * (256 - white) / 256;
        }
        blob->ramp[i][0] = v[0]; blob->ramp[i][1] = (short)cb; blob->ramp[i][2] = (short)cr;
    }
}

/* One leak of `kind` in a frame `aspect` (Q12) wide and 4096 tall. `scale` is the level's
 * Q8 top strength; `edge` the smallest soft edge (Q12 of the height). */
DRAW_CODE static void random_blob(struct x70_leak_blob *blob, struct rng *r, u32 kind, s32 aspect, u32 scale, int secondary,
                        u32 color, s32 edge)
{
    u32 u = between(r, 0, 255), top = kind == X70_LEAK_WASH ? scale * 7 / 10 : scale, strength;
    s32 cx, cy, ra, rb, angle, small;
    u32 plateau;
    strength = top <= X70_LEAK_STRENGTH_FLOOR ? top
             : X70_LEAK_STRENGTH_FLOOR + (((top - X70_LEAK_STRENGTH_FLOOR) * u * u) >> 16);
    if (kind == X70_LEAK_CORNER) {
        /* Any corner, centered 3% of the height inside to 8% outside; round to oval, any angle. */
        u32 right = between(r, 0, 1), bottom = between(r, 0, 1);
        s32 out = part(r, 4096, -30, 80);
        cx = right ? aspect + out : -out;
        cy = bottom ? 4096 + out : -out;
        ra = part(r, 4096, 250, 750);
        rb = part(r, ra, 550, 1000);
        angle = (s32)between(r, 0, 179);
        plateau = between(r, 16, 24);
    } else if (kind == X70_LEAK_STREAK) {
        /* Any edge; visible depth 5% to a third of the frame across, mostly thin; tilted up to 22 degrees. */
        u32 side = between(r, 0, 3), v = between(r, 0, 255);
        int horizontal = side >= 2;
        s32 across = horizontal ? 4096 : aspect, along = horizontal ? aspect : 4096;
        s32 depth = (s32)((v * isqrt(v << 8)) >> 8);           /* 0..254, about v^1.5 */
        s32 extent = across * (205 + 1159 * depth / 255) / 4096;
        s32 out = part(r, across, 0, 40), at = part(r, along, 100, 900), tilt;
        s32 edge_center = (side == 0 || side == 2) ? -out : across + out;
        ra = part(r, along, 200, 750);
        tilt = (s32)between(r, 0, 44) - 22;
        if (horizontal) { cx = at; cy = edge_center; angle = tilt; }
        else { cx = edge_center; cy = at; angle = 90 + tilt; }
        rb = extent + out;
        plateau = between(r, 16, 48);
    } else if (kind == X70_LEAK_FLARE) {
        /* A band across the frame at 20-70 degrees either way. */
        s32 tilt;
        cx = part(r, aspect, 100, 900);
        cy = part(r, 4096, 100, 900);
        tilt = (s32)between(r, 20, 70);
        angle = between(r, 0, 1) ? tilt : 180 - tilt;
        ra = part(r, 4096, 500, 1100);
        rb = part(r, 4096, 90, 190);
        plateau = between(r, 24, 40);
    } else {
        /* A veil over much of the frame. */
        cx = part(r, aspect, -200, 1200);
        cy = part(r, 4096, -200, 1200);
        ra = part(r, 4096, 900, 1600);
        rb = part(r, ra, 700, 1000);
        angle = (s32)between(r, 0, 179);
        plateau = 16;
    }
    if (secondary)
        strength = strength * between(r, 100, 205) >> 8;
    if (strength > 256) strength = 256;
    /* The soft edge spans (1 - sqrt(1 - 16 / plateau)) of the smaller radius: keep it at least `edge`
     * wide, or a thin band steps between the grid's nodes. */
    small = ra < rb ? ra : rb;
    if (small <= edge) {
        plateau = 16;
    } else {
        s32 rest = 4096 - edge * 4096 / small, denominator = 4096 - (rest * rest >> 12);
        u32 most = (u32)(16 * 4096 / denominator);
        if (plateau > most) plateau = most < 16 ? 16 : most;
    }
    blob->center_x = cx; blob->center_y = cy;
    blob->inverse_x = (u32)((1 << 20) / ra);
    blob->inverse_y = (u32)((1 << 20) / rb);
    blob->strength = strength;
    blob->cos = (short)sine(90 - angle);
    blob->sin = (short)sine(angle);
    blob->plateau = (unsigned short)plateau;
    blob->kind = (unsigned short)kind;
    random_ramp(blob, r, color, strength);
}

static const unsigned short level_scale[X70_LEAK_LEVELS] = {0, 115, 256, 179};

DRAW_CODE void x70_leak_plan_draw_random(struct x70_leak_plan *plan, u32 seed, u32 level, u32 color, u32 expired,
                               u32 width, u32 height)
{
    struct rng r;
    u32 roll, kind, n, i;
    s32 aspect = width && height ? (s32)(width * 4096u / height) : 4096 * 3 / 2;
    s32 edge = height ? (s32)(X70_LEAK_EDGE_CELLS_Q4 * CELL * 256u / height) : 0;   /* Q12 of the height */
    plan->level = level < X70_LEAK_LEVELS ? level : X70_LEAK_OFF;
    plan->color = color < X70_LEAK_COLORS ? color : X70_LEAK_WARM;
    plan->expired = expired ? 1 : 0;
    plan->blobs = 0;
    plan->random = 1;
    plan->aspect = (u32)aspect;
    r.state = mix32(seed ^ 0x6c657a6bu) | 1;
    identity(plan);
    if (plan->level != X70_LEAK_OFF) {
        roll = between(&r, 0, 99);
        kind = roll < 10 ? 0 : roll < 30 ? X70_LEAK_CORNER : roll < 72 ? X70_LEAK_STREAK : roll < 90 ? X70_LEAK_FLARE
                                                                                                  : X70_LEAK_WASH;
        if (kind) {
            roll = between(&r, 0, 99);
            n = roll < 68 ? 1 : roll < 94 ? 2 : 3;
            random_blob(&plan->blob[0], &r, kind, aspect, level_scale[plan->level], 0, plan->color, edge);
            for (i = 1; i < n; ++i) {
                roll = between(&r, 0, 99);
                random_blob(&plan->blob[i], &r, roll < 28 ? X70_LEAK_CORNER : roll < 80 ? X70_LEAK_STREAK : X70_LEAK_FLARE,
                            aspect, level_scale[plan->level], 1, plan->color, edge);
            }
            plan->blobs = n;
        }
    }
    if (plan->expired)
        draw_expired(plan, &r);
}

DRAW_CODE void x70_leak_plan_mirror(struct x70_leak_plan *plan)
{
    u32 b;
    for (b = 0; b < plan->blobs && b < X70_LEAK_BLOBS_MAX; ++b) {
        struct x70_leak_blob *blob = &plan->blob[b];
        if (plan->random) {
            blob->center_x = (s32)plan->aspect - blob->center_x;
            blob->sin = (short)-blob->sin;
        } else {
            blob->center_x = 4096 - blob->center_x;
        }
    }
}

int x70_leak_plan_active(const struct x70_leak_plan *plan)
{
    return plan->blobs || plan->expired;
}

/* ---- The field ---- */

static int columns_of(u32 width) { return (int)((width + CELL - 1) / CELL + 1); }

static u32 smooth_q12(u32 q)        /* smoothstep of q in Q12, Q12 result */
{
    u32 square = (q * q) >> 12;
    return (square * (3 * 4096 - 2 * q)) >> 12;
}

int x70_leak_field_build(const struct x70_leak_plan *plan, u32 width, u32 height, struct x70_leak_field *field)
{
    u32 columns, rows, i, j, b;
    if (!width || !height)
        return EINVAL_RESULT;
    columns = (u32)columns_of(width);
    rows = (height + CELL - 1) / CELL + 1;
    if (columns > X70_LEAK_NODE_COLUMNS || rows > X70_LEAK_NODE_ROWS)
        return EINVAL_RESULT;
    for (j = 0; j < rows; ++j) {
        u32 py = j * CELL;
        s32 ny = (s32)(py * 4096 / height);
        for (i = 0; i < columns; ++i) {
            u32 px = i * CELL;
            s32 nx = (s32)(px * 4096 / (plan->random ? height : width)), y = 0, cb = 0, cr = 0;
            for (b = 0; b < plan->blobs; ++b) {
                const struct x70_leak_blob *blob = &plan->blob[b];
                s32 dx, dy, w0, w1, c[3], k;
                u32 d2, t, g;
                if (plan->random) {
                    /* Rotated into the leak's axes (Q12 of the height), then Q12 of its radii. */
                    s32 ex = nx - blob->center_x, ey = ny - blob->center_y;
                    dx = ((ex * blob->cos + ey * blob->sin) >> 12) * (s32)blob->inverse_x >> 8;
                    dy = ((ey * blob->cos - ex * blob->sin) >> 12) * (s32)blob->inverse_y >> 8;
                    if (dx <= -4096 || dx >= 4096 || dy <= -4096 || dy >= 4096)
                        continue;
                } else {
                    dx = (nx - blob->center_x) * (s32)blob->inverse_x >> 8;     /* Q12 of the radius */
                    dy = (ny - blob->center_y) * (s32)blob->inverse_y >> 8;
                }
                d2 = ((u32)(dx * dx) >> 12) + ((u32)(dy * dy) >> 12);
                if (d2 >= 4096)
                    continue;
                if (plan->random) {
                    u32 q = (4096 - d2) * blob->plateau >> 4;                       /* a flat core, a soft edge */
                    g = smooth_q12(q > 4096 ? 4096 : q) * blob->strength >> 12;
                } else {
                    g = smooth_q12(4096 - d2) * blob->strength >> 12;                /* Q8, <= 256 */
                }
                t = d2 * 2;                                                          /* 0..8191: core, middle, fringe */
                for (k = 0; k < 3; ++k) {
                    if (t < 4096) { w1 = (s32)t; w0 = 4096 - w1; c[k] = (blob->ramp[0][k] * w0 + blob->ramp[1][k] * w1) >> 12; }
                    else { w1 = (s32)t - 4096; w0 = 4096 - w1; c[k] = (blob->ramp[1][k] * w0 + blob->ramp[2][k] * w1) >> 12; }
                }
                y += (s32)(g * (u32)c[0]) >> 8;
                cb += ((s32)g * c[1]) / 256;
                cr += ((s32)g * c[2]) / 256;
            }
            field->y[j * X70_LEAK_NODE_COLUMNS + i] = (unsigned char)clamp_u8(y > X70_LEAK_LIGHT_MAX ? X70_LEAK_LIGHT_MAX : y);
            field->cb[j * X70_LEAK_NODE_COLUMNS + i] = (signed char)(cb < -127 ? -127 : cb > 127 ? 127 : cb);
            field->cr[j * X70_LEAK_NODE_COLUMNS + i] = (signed char)(cr < -127 ? -127 : cr > 127 ? 127 : cr);
        }
    }
    return 0;
}

/* ---- Applying ---- */

static u32 clip8(s32 v) { return v < 0 ? 0 : v > 255 ? 255 : (u32)v; }

/* One pixel pair screened by its light (Q16 luma of each pixel, Q16 chroma). */
static inline u32 light_pair(u32 pixel, s32 la0, s32 la1, s32 lb, s32 lr, u32 noise0)
{
    u32 v0 = pixel & 255, v1 = (pixel >> 8) & 255, cb = (pixel >> 16) & 255, cr = pixel >> 24, noise1, noise2;
    s32 s0 = 255 - (s32)v0, s1 = 255 - (s32)v1, sc = 255 - (s32)((v0 + v1) >> 1);
    /* Coordinate hash: no mutable state, so any tile order gives the same pixels. */
    noise0 ^= noise0 >> 15; noise0 *= 0x2c1b3c6du; noise0 ^= noise0 >> 12;
    noise1 = noise0 >> 16;
    noise2 = (noise0 * 0x297a2d39u) >> 16;
    noise0 &= 65535;
    v0 = clip8((s32)v0 + (s32)(((u32)(la0 >> 8) * (u32)s0 + noise0) >> 16));
    v1 = clip8((s32)v1 + (s32)(((u32)(la1 >> 8) * (u32)s1 + noise1) >> 16));
    cb = clip8((s32)cb + (((lb >> 8) * sc + (s32)noise2) >> 16));
    cr = clip8((s32)cr + (((lr >> 8) * sc + (s32)(noise2 ^ 0x5555)) >> 16));
    return v0 | v1 << 8 | cb << 16 | cr << 24;
}

int x70_leak_apply(const struct x70_leak_raster *raster, const struct x70_leak_plan *plan, struct x70_leak_field *field)
{
    u32 weights[CELL], i, tiles = 0, tile_rows, tile_columns, ti, tj, expired;
    const unsigned char *luma, *cb_map, *cr_map;
    if (!raster || !raster->data || !raster->width || (raster->width & 1) || !raster->height ||
        (raster->stride & 3) || raster->stride < raster->width * 2 || ((unsigned long)raster->data & 3))
        return EINVAL_RESULT;
    if (!x70_leak_plan_active(plan))
        return 0;
    if (x70_leak_field_build(plan, raster->width, raster->height, field))
        return EINVAL_RESULT;
    for (i = 0; i < CELL; ++i) {
        u32 n = (2 * i + 1) * 128 / CELL;                 /* Q8 position of the pixel's center */
        /* Random: bilinear. Legacy: smoothstep, flat at every node (terraces on a steep edge). */
        weights[i] = plan->random ? n : (n * n * (768 - 2 * n) + 32768) >> 16;
    }
    /* Locals: the raster's stores cannot change them, so the loop does not reload them. */
    expired = plan->expired;
    luma = plan->luma; cb_map = plan->cb; cr_map = plan->cr;
    tile_columns = (raster->width + CELL - 1) / CELL;
    tile_rows = (raster->height + CELL - 1) / CELL;
    for (ti = 0; ti < tile_rows; ++ti) {
        u32 y0 = ti * CELL, y1 = y0 + CELL > raster->height ? raster->height : y0 + CELL;
        for (tj = 0; tj < tile_columns; ++tj) {
            u32 x0 = tj * CELL, x1 = x0 + CELL > raster->width ? raster->width : x0 + CELL;
            u32 n00 = ti * X70_LEAK_NODE_COLUMNS + tj, n01 = n00 + 1, n10 = n00 + X70_LEAK_NODE_COLUMNS, n11 = n10 + 1;
            s32 ky[4], kb[4], kr[4];
            u32 y;
            ky[0] = field->y[n00]; ky[1] = field->y[n01]; ky[2] = field->y[n10]; ky[3] = field->y[n11];
            kb[0] = field->cb[n00]; kb[1] = field->cb[n01]; kb[2] = field->cb[n10]; kb[3] = field->cb[n11];
            kr[0] = field->cr[n00]; kr[1] = field->cr[n01]; kr[2] = field->cr[n10]; kr[3] = field->cr[n11];
            if (!expired && !(ky[0] | ky[1] | ky[2] | ky[3]) &&
                !(kb[0] | kb[1] | kb[2] | kb[3]) && !(kr[0] | kr[1] | kr[2] | kr[3]))
                continue;
            ++tiles;
            for (y = y0; y < y1; ++y) {
                s32 wy = (s32)weights[y - y0], uy = 256 - wy;
                s32 ya = ky[0] * uy + ky[2] * wy, yb = ky[1] * uy + ky[3] * wy;
                s32 ba = kb[0] * uy + kb[2] * wy, bb = kb[1] * uy + kb[3] * wy;
                s32 ra = kr[0] * uy + kr[2] * wy, rb = kr[1] * uy + kr[3] * wy;
                /* a * (256 - w) + b * w, one multiply: the same integers as before. */
                s32 dy = yb - ya, db = bb - ba, dr = rb - ra;
                u32 *row = (u32 *)(raster->data + y * raster->stride), x;
                u32 hash_y = y * 0x5f356495u, hash_x = x0 * 0x1f123bb5u;
                if (!expired && !(ya | yb | ba | bb | ra | rb))
                    continue;                                  /* a row of the tile with no light */
                if (!expired) {
                    /* The light only: the pixels it reaches. */
                    for (x = x0; x < x1; x += 2, hash_x += 2 * 0x1f123bb5u) {
                        s32 wx = (s32)weights[x - x0];
                        s32 la0 = ya * 256 + dy * wx, la1 = ya * 256 + dy * (s32)weights[x + 1 - x0];   /* Q16 */
                        s32 lb = ba * 256 + db * wx, lr = ra * 256 + dr * wx;
                        if (la0 | la1 | lb | lr)
                            row[x >> 1] = light_pair(row[x >> 1], la0, la1, lb, lr, hash_x ^ hash_y);
                    }
                    continue;
                }
                for (x = x0; x < x1; x += 2, hash_x += 2 * 0x1f123bb5u) {
                    u32 pixel = row[x >> 1];
                    s32 wx = (s32)weights[x - x0];
                    s32 la0 = ya * 256 + dy * wx, la1 = ya * 256 + dy * (s32)weights[x + 1 - x0];
                    s32 lb = ba * 256 + db * wx, lr = ra * 256 + dr * wx;
                    pixel = luma[pixel & 255] | luma[(pixel >> 8) & 255] << 8 | cb_map[(pixel >> 16) & 255] << 16 |
                            (u32)cr_map[pixel >> 24] << 24;
                    if (la0 | la1 | lb | lr)
                        pixel = light_pair(pixel, la0, la1, lb, lr, hash_x ^ hash_y);
                    row[x >> 1] = pixel;
                }
            }
        }
    }
    return (int)tiles;
}
