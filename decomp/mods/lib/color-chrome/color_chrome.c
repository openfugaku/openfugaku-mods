/* Color Chrome / FX Blue tables and pixel rows. Integer arithmetic equal to
 * law.py's integer model (tests/qualify.py checks the tables and pixels). */
#include "x70_color_chrome.h"
#include "x70_color_chrome_law.generated.h"
#include "fm_color.h"

#define TURN X70_CHROME_TURN
#define EINVAL 22

static const unsigned short atan_table[65] = X70_CHROME_ATAN;

/* atan2(v, u) in 1/64 degree, [0, TURN). */
static unsigned int hue(int u, int v)
{
    unsigned int ax = u < 0 ? -u : u, ay = v < 0 ? -v : v;
    unsigned int lo = ax < ay ? ax : ay, hi = ax < ay ? ay : ax, t, i, a;
    if (!hi)
        return 0;
    t = (lo << 12) / hi;
    i = t >> 6;
    a = atan_table[i];
    if (i < 64)
        a += ((atan_table[i + 1] - a) * (t & 63)) >> 6;
    if (ax < ay)
        a = 90 * 64 - a;
    if (u >= 0)
        a = v >= 0 ? a : TURN - a;
    else
        a = v >= 0 ? 180 * 64 - a : 180 * 64 + a;
    return a >= TURN ? a - TURN : a;
}

static unsigned int span(unsigned int from, unsigned int to)
{
    return (to + TURN - from) % TURN;
}

/* Sector of hue h: s with h in [bounds[s], bounds[s + 1]). */
static unsigned int sector(const struct x70_chrome_config *c, unsigned int h)
{
    unsigned int s, found = 0;
    for (s = 0; s < 6; ++s)
        if (span(c->bounds[s], h) < span(c->bounds[s], c->bounds[(s + 1) % 6]))
            found = s;
    return found;
}

static int valid(const struct x70_chrome_config *c)
{
    const int *n = &c->planes[0][0];
    unsigned int i;
    if (c->kappa[0] >= 1u << 20 || c->kappa[1] >= 1u << 20)
        return 0;
    if (c->nodes > 1)
        return 0;
    for (i = 0; i < 12; ++i)
        if (n[i] <= -2048 || n[i] >= 2048)
            return 0;
    for (i = 0; i < 6; ++i) {
        if (c->bounds[i] >= TURN || c->family[i] > 1 || c->scale[i] > 1024)
            return 0;
        if (i && c->bounds[i] <= c->bounds[i - 1])
            return 0;
    }
    return 1;
}

static unsigned int relu(int a)
{
    return a > 0 ? (unsigned int)a : 0;
}

/* A row function flat at 128 over at least half its input halves D there: D is rounded to an even value, so that
 * drop is the law's rounded once (an odd D rounds again, ties up). */
static unsigned int halves(const struct x70_chrome_shape *s)
{
    return !s->primary[0] && s->secondary[0] == 128 && s->codes[0] >= 128;
}

/* (product >> shift) rounded, to an even value when `even`. Beyond 8 bits (a chroma no color in the cube reaches at
 * that strength) the drop saturates. */
static unsigned int drop(unsigned long long product, unsigned int shift, unsigned int even)
{
    unsigned int d = (unsigned int)((product + (1ull << (shift + even - 1))) >> (shift + even)) << even;
    return d > 255 ? 255u >> even << even : d;
}

/* The sector law's map entry at (u, v), half units. */
static unsigned int sector_entry(const struct x70_chrome_config *c, int u, int v)
{
    unsigned int s = sector(c, hue(u, v)), f = c->family[s];
    const int *n = c->planes[2 * f];
    /* Twice the half-plane amount, times the row's scale: < 2^32 by valid(). */
    unsigned int a = (relu(n[0] * u + n[1] * v) + relu(n[2] * u + n[3] * v)) * c->scale[s];
    unsigned int d = drop((unsigned long long)a * c->kappa[f], 33, halves(&c->shapes[f]));
    if (d) {
        /* Y - min(R, G, B), BT.601 full range, Q12 coefficients, half units. */
        struct fm_color_rgb_delta_q12 delta = fm_color_ycbcr601_chroma_to_rgb_delta_q12(u, v);
        int m = delta.red, g = delta.green, b = delta.blue;
        unsigned int share;
        m = g < m ? g : m;
        m = b < m ? b : m;
        share = (unsigned int)(-m + 4096) >> 13;
        if (share > 255)
            share = 255;
        return share | share << 8 | d << (16 + 8 * f);
    }
    return 0;
}

/* The node law's map entry at (u, v), half units: the largest header plane, and the two nodes' rows around the angle
 * from +Cr to +Cb mixed linearly. */
static unsigned int node_entry(const struct x70_chrome_config *c, int u, int v)
{
    unsigned int i, s, next, h, w, a = 0, share, d[2], scale[2] = {0, 0};
    /* A gray pair's bin: the amount is 0 at (128, 128), not at the bin's center. */
    if (u == 1 && v == 1)
        return 0;
    for (i = 0; i < 6; ++i) {
        unsigned int plane = relu(c->planes[i][0] * u + c->planes[i][1] * v);
        a = plane > a ? plane : a;      /* 2048 A */
    }
    if (!a)
        return 0;
    h = hue(v, u);
    s = sector(c, h);
    next = s == 5 ? 0 : s + 1;
    w = (span(c->bounds[s], h) << 12) / span(c->bounds[s], c->bounds[next]);
    scale[c->family[s]] += c->scale[s] * (4096 - w);
    scale[c->family[next]] += c->scale[next] * w;
    for (i = 0; i < 2; ++i)
        d[i] = drop((unsigned long long)a * scale[i], 31, halves(&c->shapes[i]));
    if (!(d[0] | d[1]))
        return 0;
    share = (a + 1024) >> 11;
    if (share > 255)
        share = 255;
    return share | share << 8 | d[0] << 16 | d[1] << 24;
}

int x70_chrome_prepare(const struct x70_chrome_config *c, struct x70_chrome_tables *t)
{
    unsigned int cb, cr, f, x;
    t->ready = 0;
    if (!valid(c))
        return -EINVAL;
    t->config = *c;
    t->dense = 1;
    for (x = 0; x < 6; ++x)
        t->dense &= c->scale[x] != 0;
    for (x = 0; x < 256; ++x)
        t->gates[x] = 0;
    for (f = 0; f < 2; ++f) {
        const struct x70_chrome_shape *s = &c->shapes[f];
        for (x = 0; x < 256; ++x) {
            unsigned int i = (x >= (unsigned int)s->codes[0]) + (x >= (unsigned int)s->codes[1]) +
                             (x >= (unsigned int)s->codes[2]);
            int value = s->secondary[i] + ((s->primary[i] * (int)x) >> 8);
            t->gates[x] |= (unsigned int)(value < 0 ? 0 : value > 255 ? 255 : value) << (16 * f);
        }
    }
    /* Each 2 x 2 (Cb, Cr) bin at its center, in half units u = 2 (Cb + 0.5 - 128). An entry of 0 has no drop, so the
     * row skips the pair. */
    for (cr = 0; cr < 256; cr += 2)
        for (cb = 0; cb < 256; cb += 2) {
            int u = 2 * (int)cb + 1 - 256, v = 2 * (int)cr + 1 - 256;
            t->map[(cr >> 1) << 7 | cb >> 1] = c->nodes ? node_entry(c, u, v) : sector_entry(c, u, v);
        }
    t->ready = 1;
    return 0;
}

void x70_chrome_row(unsigned int *pairs, unsigned int count, const unsigned int *map,
                    const unsigned int *gates);     /* row.S */
void x70_chrome_row_dense(unsigned int *pairs, unsigned int count, const unsigned int *map,
                          const unsigned int *gates);   /* row.S, count > 8 */

int x70_chrome_rows(const struct x70_chrome_tables *t, unsigned char *rows,
                    unsigned int pairs, unsigned int count, unsigned int stride)
{
    unsigned int r;
    if (!t->ready || ((__UINTPTR_TYPE__)rows & 3) || (stride & 3) || pairs * 4 > stride)
        return -EINVAL;
    for (r = 0; r < count; ++r)
        (t->dense && pairs > 8 ? x70_chrome_row_dense : x70_chrome_row)(
            (unsigned int *)(rows + r * stride), pairs, t->map, t->gates);
    return 0;
}
