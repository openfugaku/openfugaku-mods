/* A film's table computed from its curves (include/film_derive.h). No firmware calls. */
#include "film_derive.h"

/* The engine's piecewise cubic Bezier at a 12-bit input (lib/films/toe's `curve`; emulator/film_stage.py bezier:
 * t in 9 bits, rounded): segment k spans 16 << (segments[k] & 7) inputs through points 3k..3k+3. */
static unsigned int curve(const unsigned char *segments, const unsigned short *p, unsigned int x)
{
    unsigned int k, start = 0, shift;
    for (k = 0; k != 9; ++k) {
        shift = 4 + (segments[k] & 7);
        if (x < start + (1u << shift)) {
            unsigned long long t = (unsigned long long)(x - start) << 9 >> shift, u = 512 - t;
            return (unsigned int)((u*u*u*p[3*k] + 3*u*u*t*p[3*k + 1] + 3*u*t*t*p[3*k + 2] + t*t*t*p[3*k + 3]
                                   + (1ull << 26)) >> 27);
        }
        start += 1u << shift;
    }
    return p[27];
}

/* A channel curve at matrix output x in 1/256 of a 12-bit step. */
static unsigned int channel(const unsigned short *c, unsigned int x)
{
    unsigned int i = x >> 12, f = x & 4095;
    if (i >= FILM_DERIVE_SAMPLES - 1)
        return c[FILM_DERIVE_SAMPLES - 1];
    return (unsigned int)((int)c[i] + (((int)c[i + 1] - (int)c[i]) * (int)f + 2048) / 4096);
}

int film_derive_prepare(struct film_derive *d, const struct film_derive_stage *stage,
                        const unsigned short channels[3][FILM_DERIVE_SAMPLES])
{
    const short *c = stage->chroma;
    long long det = (long long)c[0] * c[3] - (long long)c[1] * c[2];
    unsigned int i, k, x = 0, low = curve(stage->segments, stage->points, 0), high = low;
    if (!det)
        return -22;
    d->stage = *stage;
    d->inverse[0] = (int)(((long long)c[3] << 26) / det);
    d->inverse[1] = (int)((-(long long)c[1] << 26) / det);
    d->inverse[2] = (int)((-(long long)c[2] << 26) / det);
    d->inverse[3] = (int)(((long long)c[0] << 26) / det);
    /* The stage curve never decreases (taken so): for each output step, the matrix output that gives it, between
     * the 12-bit inputs on either side; outputs past the curve's ends take its ends. */
    for (i = 0; i != FILM_DERIVE_LUT; ++i) {
        unsigned int u = i * 16 < 16383 ? i * 16 : 16383, at;
        while (x < 4095 && high < u) {
            unsigned int next = curve(stage->segments, stage->points, ++x);
            low = high;
            high = next > high ? next : high;
        }
        if (!x || high <= u)
            at = (x < 4095 || high >= u ? x : 4096) << 8;
        else
            at = ((x - 1) << 8) + (high > low ? ((u - low) << 8) / (high - low) : 256);
        for (k = 0; k != 3; ++k)
            d->lut[k][i] = (unsigned short)channel(channels[k], at);
    }
    return 0;
}

static int clip(int v, int low, int high)
{
    return v < low ? low : v > high ? high : v;
}

/* Chroma gain of the band holding luma y8 (1/256 code), Q16. */
static int band_gain(const struct film_derive_stage *s, int y8)
{
    int y = clip((y8 + 128) >> 8, 0, 255);
    unsigned int band = 0;
    while (band != 4 && s->bounds[band] <= y)
        ++band;
    return (int)s->gains[band] * 256 + (s->corrections[band] * y8) / 256;
}

/* v8 (a code in 1/256, 0..65280) through channel k: the channel curve at the matrix output whose stage curve
 * output is v8, back in 1/256 code. */
static int through(const struct film_derive *d, unsigned int k, int v8)
{
    unsigned int u = ((unsigned int)clip(v8, 0, 65280) * 16383u + 32640u) / 65280u, i = u >> 4, f = u & 15;
    int a = d->lut[k][i], b = d->lut[k][i + 1 < FILM_DERIVE_LUT ? i + 1 : i];
    return (int)(((unsigned int)(a + ((b - a) * (int)f + 8) / 16) * 65280u + 8191u) / 16383u);
}

/* The knot cell of v8 on one axis: the lower node and the Q8 weight of the upper. */
static unsigned int cell(const unsigned char *knots, unsigned int size, int v8, unsigned int *weight)
{
    unsigned int i = 0;
    while (i + 2 < size && v8 >= knots[i + 1] * 256)
        ++i;
    *weight = (unsigned int)(v8 - knots[i] * 256) / (unsigned int)(knots[i + 1] - knots[i]);
    return i;
}

/* atan(i / 128) in 1/65536 turn, and 65535 sin^2(pi / 2 * i / 128): read with linear weights. */
static const unsigned short arctangent[129] = {
    0, 81, 163, 244, 326, 407, 489, 570, 651, 732, 813, 894,
    975, 1056, 1136, 1217, 1297, 1377, 1457, 1537, 1617, 1696, 1775, 1854,
    1933, 2012, 2090, 2168, 2246, 2324, 2401, 2478, 2555, 2632, 2708, 2784,
    2860, 2935, 3010, 3085, 3159, 3233, 3307, 3380, 3453, 3526, 3599, 3670,
    3742, 3813, 3884, 3955, 4025, 4095, 4164, 4233, 4302, 4370, 4438, 4505,
    4572, 4639, 4705, 4771, 4836, 4901, 4966, 5030, 5094, 5157, 5220, 5282,
    5344, 5406, 5467, 5528, 5589, 5649, 5708, 5768, 5826, 5885, 5943, 6000,
    6058, 6114, 6171, 6227, 6282, 6337, 6392, 6446, 6500, 6554, 6607, 6660,
    6712, 6764, 6815, 6867, 6917, 6968, 7018, 7068, 7117, 7166, 7214, 7262,
    7310, 7358, 7405, 7451, 7498, 7544, 7589, 7635, 7679, 7724, 7768, 7812,
    7856, 7899, 7942, 7984, 8026, 8068, 8110, 8151, 8192
};
static const unsigned short window[129] = {
    0, 10, 39, 89, 158, 246, 355, 482, 630, 796, 982, 1187,
    1411, 1654, 1915, 2196, 2494, 2811, 3146, 3499, 3869, 4257, 4662, 5084,
    5522, 5977, 6448, 6935, 7438, 7956, 8488, 9036, 9597, 10173, 10762, 11365,
    11980, 12608, 13248, 13900, 14563, 15237, 15922, 16616, 17321, 18035, 18758, 19489,
    20228, 20975, 21728, 22489, 23256, 24028, 24806, 25588, 26375, 27166, 27960, 28756,
    29556, 30357, 31160, 31963, 32767, 33572, 34375, 35178, 35979, 36779, 37575, 38369,
    39160, 39947, 40729, 41507, 42279, 43046, 43807, 44560, 45307, 46046, 46777, 47500,
    48214, 48919, 49613, 50298, 50972, 51635, 52287, 52927, 53555, 54170, 54773, 55362,
    55938, 56499, 57047, 57579, 58097, 58600, 59087, 59558, 60013, 60451, 60873, 61278,
    61666, 62036, 62389, 62724, 63041, 63339, 63620, 63881, 64124, 64348, 64553, 64739,
    64905, 65053, 65180, 65289, 65377, 65446, 65496, 65525, 65535
};

/* table at x / 32768 (x 0..32768). */
static unsigned int read(const unsigned short *table, unsigned int x)
{
    unsigned int i = x >> 8, f = x & 255;
    return i >= 128 ? table[128] : table[i] + (((int)table[i + 1] - (int)table[i]) * (int)f + 128) / 256;
}

/* atan2(cr, cb) in 1/65536 turn. */
static unsigned int angle(int cb, int cr)
{
    unsigned int x = (unsigned int)(cb < 0 ? -cb : cb), y = (unsigned int)(cr < 0 ? -cr : cr), a;
    if (!x && !y)
        return 0;
    a = y <= x ? read(arctangent, (unsigned int)(((unsigned long long)y << 15) / x))
               : 16384u - read(arctangent, (unsigned int)(((unsigned long long)x << 15) / y));
    if (cb < 0)
        a = 32768u - a;
    return (cr < 0 ? 0u - a : a) & 0xffffu;
}

static unsigned int root(unsigned long long v)
{
    unsigned long long r = 0, bit = 1ull << 40;
    while (bit > v)
        bit >>= 2;
    for (; bit; bit >>= 2) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else
            r >>= 1;
    }
    return (unsigned int)r;
}

/* A band group at key k8 (1/256 code), Q16. */
static int group(const unsigned char *knots, unsigned int count, const short *offsets, const unsigned short *gains,
                 int k8)
{
    unsigned int band = 0;
    while (band != count && knots[band] * 256 <= k8)
        ++band;
    return (int)gains[band] * 256 + (offsets[band] * k8) / 256;
}

/* The bank's chroma gain minus 1 at a color (1/256 codes, chroma about neutral), Q16. */
static int bank_gain(const struct film_derive_bank *b, int y, int cb, int cr)
{
    int d = (short)(angle(cb, cr) - b->axis);
    unsigned int away = (unsigned int)(d < 0 ? -d : d), width = d < 0 ? b->below : b->above;
    long long g;
    if (away >= width)
        return 0;
    g = (long long)b->strength * (int)read(window, 32768u - (unsigned int)(((unsigned long long)away << 15) / width));
    g = (g >> 8) * group(b->luma_knots, 3, b->luma_offsets, b->luma_gains, y);
    g = (g >> 16) * group(b->chroma_knots, 2, b->chroma_offsets, b->chroma_gains,
                          (int)root((unsigned long long)((long long)cb * cb + (long long)cr * cr)));
    return (int)(g >> 16);
}

/* The change the table `after` makes to a color (1/256 code, chroma about neutral), read at its place in the RGB
 * cube (clipped to it) with trilinear weights. */
static void change_at(const unsigned int *after, unsigned int size, const unsigned char *knots, int y, int cb, int cr,
                      int change[3])
{
    int ar = cr * 1024 / 730, ab = cb * 1024 / 578, v[3];
    unsigned int w[3], at[3], corner;
    long long sy = 0, sb = 0, sr = 0;
    v[0] = clip(y + ar, 0, 65280);
    v[1] = clip(y - (306 * ar + 117 * ab) / 601, 0, 65280);
    v[2] = clip(y + ab, 0, 65280);
    at[0] = cell(knots, size, v[0], &w[0]);
    at[1] = cell(knots + size, size, v[1], &w[1]);
    at[2] = cell(knots + 2 * size, size, v[2], &w[2]);
    for (corner = 0; corner != 8; ++corner) {
        unsigned int x = corner & 1, yy = corner >> 1 & 1, z = corner >> 2;
        unsigned int word = after[(at[0] + x) + size * ((at[1] + yy) + size * (at[2] + z))];
        long long weight = (long long)(x ? w[0] : 256 - w[0]) * (yy ? w[1] : 256 - w[1]) * (z ? w[2] : 256 - w[2]);
        sy += weight * (word >> 11 & 0x3ff);
        sb += weight * (word & 0x7ff);
        sr += weight * (word >> 21);
    }
    /* Sums are Q24 of quarter (luma) and eighth (chroma) codes, each + 128 codes. */
    change[0] = (int)((sy + (1 << 17)) >> 18) - 32768;
    change[1] = (int)((sb + (1 << 18)) >> 19) - 32768;
    change[2] = (int)((sr + (1 << 18)) >> 19) - 32768;
}

void film_derive_nodes(const struct film_derive *d, unsigned int level, const struct film_derive_bank *bank,
                       const unsigned int *after, unsigned int size, const unsigned char *knots, unsigned int *out)
{
    const struct film_derive_stage *s = &d->stage;
    const short *c = s->chroma;
    unsigned int ri, gi, bi, n = 0;
    for (bi = 0; bi != size; ++bi)
        for (gi = 0; gi != size; ++gi)
            for (ri = 0; ri != size; ++ri, ++n) {
                int R = knots[ri], G = knots[size + gi], B = knots[2 * size + bi];
                /* The node's color: full-range BT.601, 1/256 code. */
                int y0 = (19595 * R + 38470 * G + 7471 * B + 128) >> 8;
                int cb0 = (-11058 * R - 21710 * G + 32768 * B + 128) >> 8;
                int cr0 = (32768 * R - 27439 * G - 5329 * B + 128) >> 8;
                /* The stage undone: bands, 2 x 2 (its pair is Cr = (R - Y) 730 / 1024, Cb = (B - Y) 578 / 1024). */
                int f = band_gain(s, y0), a, b, dr, db, r, g, bl, y, cr, cb, dy, dcb, dcr;
                long long t;
                a = cr0 * 1024 / 730;
                b = cb0 * 1024 / 578;
                a = a < 0 ? -(int)(((unsigned int)-a << 16) / (unsigned int)f) : (int)(((unsigned int)a << 16) / (unsigned int)f);
                b = b < 0 ? -(int)(((unsigned int)-b << 16) / (unsigned int)f) : (int)(((unsigned int)b << 16) / (unsigned int)f);
                dr = (int)(((long long)d->inverse[0] * a + (long long)d->inverse[1] * b) >> 16);
                db = (int)(((long long)d->inverse[2] * a + (long long)d->inverse[3] * b) >> 16);
                r = y0 + dr;
                bl = y0 + db;
                g = (1024 * y0 - 306 * r - 117 * bl) / 601;
                /* The film's channel curves, then the stage's pair, 2 x 2 at COLOR's level and bands again. */
                r = through(d, 0, r);
                g = through(d, 1, g);
                bl = through(d, 2, bl);
                y = (306 * r + 601 * g + 117 * bl + 512) >> 10;
                dr = r - y;
                db = bl - y;
                t = (long long)(c[0] * dr + c[1] * db) * 730 * (int)level;
                cr = clip((int)(t >> 27), -32768, 32704);
                t = (long long)(c[3] * db + c[2] * dr) * 578 * (int)level;
                cb = clip((int)(t >> 27), -32768, 32704);
                f = band_gain(s, y);
                cr = clip((int)(((long long)cr * f) >> 16), -32768, 32512);
                cb = clip((int)(((long long)cb * f) >> 16), -32768, 32512);
                if (bank) {
                    int gain = bank_gain(bank, y, cb, cr);
                    cb += (int)(((long long)cb * gain) >> 16);
                    cr += (int)(((long long)cr * gain) >> 16);
                }
                if (after) {
                    int change[3];
                    change_at(after, size, knots, y, cb, cr, change);
                    y += change[0];
                    cb += change[1];
                    cr += change[2];
                }
                dy = clip(y - y0, -32768, 32512);
                dcb = clip(cb - cb0, -32768, 32512);
                dcr = clip(cr - cr0, -32768, 32512);
                out[n] = (unsigned int)((dcb + 32768 + 16) >> 5) | (unsigned int)((dy + 32768 + 32) >> 6) << 11 |
                         (unsigned int)((dcr + 32768 + 16) >> 5) << 21;
            }
}

void film_derive_then(unsigned int *nodes, unsigned int size, const unsigned char *knots,
                      void (*map)(void *context, int ycc[3]), void *context)
{
    unsigned int ri, gi, bi, n = 0;
    for (bi = 0; bi != size; ++bi)
        for (gi = 0; gi != size; ++gi)
            for (ri = 0; ri != size; ++ri, ++n) {
                int R = knots[ri], G = knots[size + gi], B = knots[2 * size + bi], v[3], dy, dcb, dcr;
                int y0 = (19595 * R + 38470 * G + 7471 * B + 128) >> 8;
                int cb0 = (-11058 * R - 21710 * G + 32768 * B + 128) >> 8;
                int cr0 = (32768 * R - 27439 * G - 5329 * B + 128) >> 8;
                unsigned int word = nodes[n];
                v[0] = clip(y0 + (int)(word >> 11 & 0x3ff) * 64 - 32768, 0, 65280);
                v[1] = clip(cb0 + (int)(word & 0x7ff) * 32 - 32768, -32768, 32512);
                v[2] = clip(cr0 + (int)(word >> 21) * 32 - 32768, -32768, 32512);
                map(context, v);
                dy = clip(v[0] - y0, -32768, 32512);
                dcb = clip(v[1] - cb0, -32768, 32512);
                dcr = clip(v[2] - cr0, -32768, 32512);
                nodes[n] = (unsigned int)((dcb + 32768 + 16) >> 5) | (unsigned int)((dy + 32768 + 32) >> 6) << 11 |
                           (unsigned int)((dcr + 32768 + 16) >> 5) << 21;
            }
}

void film_derive_before(const unsigned int *table, unsigned int size, const unsigned char *knots,
                        void (*map)(void *context, int ycc[3]), void *context, unsigned int *out)
{
    unsigned int ri, gi, bi, n = 0;
    for (bi = 0; bi != size; ++bi)
        for (gi = 0; gi != size; ++gi)
            for (ri = 0; ri != size; ++ri, ++n) {
                int R = knots[ri], G = knots[size + gi], B = knots[2 * size + bi], v[3], change[3] = {0, 0, 0};
                int y0 = (19595 * R + 38470 * G + 7471 * B + 128) >> 8;
                int cb0 = (-11058 * R - 21710 * G + 32768 * B + 128) >> 8;
                int cr0 = (32768 * R - 27439 * G - 5329 * B + 128) >> 8;
                v[0] = y0, v[1] = cb0, v[2] = cr0;
                map(context, v);
                v[0] = clip(v[0], 0, 65280);
                v[1] = clip(v[1], -32768, 32512);
                v[2] = clip(v[2], -32768, 32512);
                if (table)
                    change_at(table, size, knots, v[0], v[1], v[2], change);
                out[n] = (unsigned int)((clip(v[1] + change[1] - cb0, -32768, 32512) + 32768 + 16) >> 5) |
                         (unsigned int)((clip(v[0] + change[0] - y0, -32768, 32512) + 32768 + 32) >> 6) << 11 |
                         (unsigned int)((clip(v[2] + change[2] - cr0, -32768, 32512) + 32768 + 16) >> 5) << 21;
            }
}

static float range(float value, float low, float high)
{
    return value < low ? low : value > high ? high : value;
}

static float sample(const unsigned short *curve, unsigned int steps, float x)
{
    float at = range(x, 0, 1) * (float)steps;
    unsigned int i = (unsigned int)at;
    if (i == steps)
        return curve[i] * (1.0f / 16383.0f);
    return (curve[i] + ((int)curve[i + 1] - (int)curve[i]) * (at - i)) * (1.0f / 16383.0f);
}

static float dot(const float *row, const float x[3])
{
    return row[0] * x[0] + row[1] * x[1] + row[2] * x[2];
}

static float profile_gain(const struct film_derive_profile *profile, float y)
{
    unsigned int band = 0, code = (unsigned int)(y + 0.5f);
    while (band < 4 && profile->bounds[band] <= code)
        ++band;
    return (profile->gains[band] + profile->corrections[band] * y * (1.0f / 256.0f)) * (1.0f / 256.0f);
}

static void profile_input(const struct film_derive_profile_pair *pair, float color,
                          const float node[3], float input[3])
{
    unsigned int i;
    float y = node[0], gain = profile_gain(&pair->source, y) * color;
    float cr = node[2] / gain * (1024.0f / 730.0f);
    float cb = node[1] / gain * (1024.0f / 578.0f);
    const float *inverse = pair->inverse_chroma;
    float dr = inverse[0] * cr + inverse[1] * cb;
    float db = inverse[2] * cr + inverse[3] * cb;
    float matrix[3] = {y + dr, y - (306 * dr + 117 * db) * (1.0f / 601.0f), y + db};
    for (i = 0; i < 3; ++i)
        matrix[i] = sample(pair->inverse_curves[i], FILM_DERIVE_LUT - 1, matrix[i] * (1.0f / 255.0f));
    for (i = 0; i < 3; ++i)
        input[i] = range(dot(pair->inverse_matrix + i * 3, matrix), 0, 1);
}

static void profile_output(const struct film_derive_profile *profile, float color,
                           const float input[3], float output[3])
{
    unsigned int i;
    float rgb[3];
    for (i = 0; i < 3; ++i)
        rgb[i] = sample(profile->curves[i], FILM_DERIVE_SAMPLES - 1, dot(profile->matrix + i * 3, input)) * 255;
    float y = (306 * rgb[0] + 601 * rgb[1] + 117 * rgb[2]) * (1.0f / 1024.0f);
    float dr = rgb[0] - y, db = rgb[2] - y;
    const float *c = profile->chroma;
    float cr = (c[0] * dr + c[1] * db) * (730.0f / 1024.0f) * color;
    float cb = (c[2] * dr + c[3] * db) * (578.0f / 1024.0f) * color;
    float gain = profile_gain(profile, y);
    output[0] = y;
    output[1] = range(range(cb, -128, 127.75f) * gain, -128, 127);
    output[2] = range(range(cr, -128, 127.75f) * gain, -128, 127);
}

void film_derive_profiles(const struct film_derive_profile_pair *pair, unsigned int level,
                          const unsigned int *after, unsigned int size,
                          const unsigned char *knots, unsigned int *out)
{
    unsigned int b, g, r;
    float color = level * (1.0f / 128.0f);
    for (b = 0; b < size; ++b)
        for (g = 0; g < size; ++g)
            for (r = 0; r < size; ++r) {
                float red = knots[r], green = knots[size + g], blue = knots[2 * size + b];
                float node[3] = {
                    0.299f * red + 0.587f * green + 0.114f * blue,
                    -0.168736f * red - 0.331264f * green + 0.5f * blue,
                    0.5f * red - 0.418688f * green - 0.081312f * blue,
                };
                float input[3], source[3], target[3];
                int change[3];
                unsigned int i, delta[3];
                profile_input(pair, color, node, input);
                profile_output(&pair->source, color, input, source);
                profile_output(&pair->target, color, input, target);
                change_at(after, size, knots, (int)(target[0] * 256), (int)(target[1] * 256),
                          (int)(target[2] * 256), change);
                for (i = 0; i < 3; ++i) {
                    float d = target[i] - source[i] + change[i] * (1.0f / 256.0f);
                    delta[i] = (unsigned int)((range(d, -128, 127) + 128) * (i ? 8 : 4) + 0.5f);
                }
                *out++ = delta[1] | delta[0] << 11 | delta[2] << 21;
            }
}
