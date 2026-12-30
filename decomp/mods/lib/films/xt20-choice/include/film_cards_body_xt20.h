/* The X-T20 2.11 card-film recipe conversion for lib/films' xpp/cards.c: a loaded film
 * (struct film_recipe) becomes a film_body_recipe. A card film keeps PROVIA's stock processing
 * beneath it (XT20_KEEP_SLOT; its stored film is PROVIA) and every group its file does not
 * give: film_sources marks a stock base's groups as not given (STOCK_MARK, then the base's stored film
 * value), and those reach the recipe as XT20_KEEP_* bits over the slot of that stock film. The X-T20 film curve uses the standard segments
 * 2,2,3,4,5,5,5,6,6; a file with other widths is refitted, as lib/films/picker/xpp/generate.py fits
 * the X100VI curves (least squares per segment, integer arithmetic). A file whose combined
 * curve is an added film's own takes that film's channel curves, Highlight/Shadow family
 * and its kept curve and base slot too (LEICA X's zero points keep the stock curve beneath
 * it). Included by cards.c, which defines film_card_refits. */
#ifndef FILM_CARDS_BODY_H
#define FILM_CARDS_BODY_H
#include "film_sims.h"
#include "film_body_xt20.h"

#define STOCK_MARK 0x7fff       /* film_sources: a group a stock base does not give */

/* The graph test reads film_card_recipes[slot].points at these offsets. */
typedef char card_recipe_layout[sizeof(film_body_recipe) == 224 &&
                                __builtin_offsetof(film_body_recipe, points) == 54 ? 1 : -1];

extern volatile unsigned int film_card_refits;

/* refit: begin (tests/test_card_refit.py compiles this part on the host) */
static const unsigned char standard[9] = { 2, 2, 3, 4, 5, 5, 5, 6, 6 };

/* a / b for b > 0 without libgcc (the mod build links none): restoring division. */
static long long divide(long long a, long long b)
{
    unsigned long long n = a < 0 ? -(unsigned long long)a : (unsigned long long)a, q = 0, r = 0;
    int bit;
    for (bit = 63; bit >= 0; --bit) {
        r = r << 1 | ((n >> bit) & 1);
        if (r >= (unsigned long long)b) { r -= (unsigned long long)b; q |= 1ull << bit; }
    }
    return a < 0 ? -(long long)q : (long long)q;
}

/* The curve at x (Q16 of the 256-wide domain), Q4: cubic Bezier pieces of the given
 * segment exponents, as the stock curve record and generate.py's evaluate(). */
static long long evaluate(const unsigned char *exponents, const unsigned short *points, long long x)
{
    long long start = 0, s, u;
    unsigned int i;
    for (i = 0; i < 9; ++i) {
        long long width = 1ll << exponents[i];
        if (x < (start + width) << 16 || i == 8) {
            const unsigned short *p = points + 3 * i;
            s = (x - (start << 16)) >> (1 + exponents[i]);     /* Q15 of the segment */
            if (s < 0) s = 0;
            if (s > 32768) s = 32768;
            u = 32768 - s;
            return (u * u * u * p[0] + 3 * u * u * s * p[1] + 3 * u * s * s * p[2] +
                    s * s * s * p[3] + (1ll << 40)) >> 41;
        }
        start += width;
    }
    return 0;
}

static unsigned short clamp14(long long v)
{
    return (unsigned short)(v < 0 ? 0 : v > 16383 ? 16383 : v);
}

/* Least-squares cubic pieces on the standard segments, ends sampled from the source curve
 * (generate.py's fit_standard, with 64 samples per segment). */
#define SAMPLES 64
static void refit(const unsigned char *exponents, const unsigned short *source, unsigned short *out)
{
    long long start = 0;
    unsigned int i, j;
    out[0] = clamp14((evaluate(exponents, source, 0) + 8) >> 4);
    for (i = 0; i < 9; ++i) {
        long long width = 1ll << standard[i], aa = 0, ab = 0, bb = 0, ay = 0, by = 0, det, p0, p3;
        p0 = out[3 * i];
        p3 = clamp14((evaluate(exponents, source, (start + width) << 16) + 8) >> 4);
        for (j = 1; j <= SAMPLES; ++j) {
            long long s = (unsigned int)(j * 32768u) / (SAMPLES + 1), u = 32768 - s;
            long long a = (3 * u * u * s) >> 30, b = (3 * u * s * s) >> 30;     /* Q15 */
            long long y = evaluate(exponents, source, (start << 16) + 2 * width * s) -
                          ((u * u * u * p0 + s * s * s * p3) >> 41);           /* Q4 */
            aa += a * a; ab += a * b; bb += b * b; ay += a * y; by += b * y;
        }
        aa >>= 8; ab >>= 8; bb >>= 8; ay >>= 8; by >>= 8;
        /* With a in Q15 and y in Q4, sum(a*y) / sum(a*a) is the control in curve units
         * times 2^-11 (2^19 / 2^30), so the determinant is scaled down by 2^11. */
        det = (aa * bb - ab * ab) >> 11;
        if (det > 0) {
            long long c1 = ay * bb - by * ab, c2 = by * aa - ay * ab;
            out[3 * i + 1] = clamp14(divide(2 * c1 + (c1 < 0 ? -det : det), 2 * det));
            out[3 * i + 2] = clamp14(divide(2 * c2 + (c2 < 0 ? -det : det), 2 * det));
        } else {
            out[3 * i + 1] = (unsigned short)p0;
            out[3 * i + 2] = (unsigned short)p3;
        }
        out[3 * i + 3] = (unsigned short)p3;
        start += width;
    }
}

/* refit: end */

static int same_points(const unsigned short *a, const unsigned short *b)
{
    unsigned int i;
    for (i = 0; i < 28; ++i)
        if (a[i] != b[i]) return 0;
    return 1;
}

static void convert(const struct film_recipe *in, film_body_recipe *out)
{
    unsigned int i, j, standard_curve = 1, luma_given, neutral;
    film_body_recipe r = { 0 };
    const short *const stock = in->matrix[0] == STOCK_MARK ? in->matrix : in->chroma[0] == STOCK_MARK ? in->chroma : 0;

    r.keep = XT20_KEEP_SLOT;
    r.base = (unsigned char)(stock ? stock[1] : in->points[0] == STOCK_MARK ? in->points[1] : 0);
    if (in->matrix[0] == STOCK_MARK) r.keep |= XT20_KEEP_MATRIX;
    else for (i = 0; i < 9; ++i) r.matrix[i] = in->matrix[i];
    if (in->chroma[0] == STOCK_MARK) r.keep |= XT20_KEEP_CHROMA;
    else for (i = 0; i < 4; ++i) r.chroma[i] = in->chroma[i];
    luma_given = in->corrections[0] != STOCK_MARK || in->gains[0] != STOCK_MARK;
    for (i = 0; i < 4; ++i) {
        r.bounds[i] = in->bounds[i];
        luma_given |= in->bounds[i] != 0;
    }
    if (!luma_given) r.keep |= XT20_KEEP_LUMA;
    neutral = 1;
    for (i = 0; i < 5; ++i) {
        r.corrections[i] = in->corrections[0] == STOCK_MARK ? 0 : in->corrections[i];
        r.gains[i] = in->gains[0] == STOCK_MARK ? 256 : in->gains[i];
        neutral &= r.corrections[i] == 0 && r.gains[i] == 256;
    }
    r.luma = luma_given && !neutral;
    if (in->points[0] == STOCK_MARK) {
        r.keep |= XT20_KEEP_CURVE;
    } else {
        for (i = 0; i < 9; ++i) standard_curve &= in->segments[i] == standard[i];
        if (standard_curve) {
            for (i = 0; i < 28; ++i) r.points[i] = in->points[i];
            for (i = 0; i < FILM_BODY_COUNT; ++i)
                if (same_points(r.points, FILM_BODY_RECIPES[i].points)) {
                    const film_body_recipe *f = &FILM_BODY_RECIPES[i];
                    r.highlight_family = f->highlight_family;
                    r.channels = f->channels;
                    /* Only the curve group follows the match: a file's own matrix, chroma
                     * and luma stay as converted above. */
                    r.keep |= f->keep & (XT20_KEEP_CURVE | XT20_HIGHLIGHT_LOWER);
                    r.base = f->base;
                    for (j = 0; j < 28; ++j) { r.points2[j] = f->points2[j]; r.points3[j] = f->points3[j]; }
                    break;
                }
        } else {
            refit(in->segments, in->points, r.points);
            ++film_card_refits;
        }
    }
    *out = r;
}

#endif
