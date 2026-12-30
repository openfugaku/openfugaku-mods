/* The card-film recipe conversion of the bodies whose film curve is a channel31 record (X-T3 5.11, X-T4 2.12,
 * X-S10 3.11), for lib/films/picker/xpp/cards.c: a loaded film (struct film_user) becomes a film_body_recipe. A card
 * film runs on the stock slot of its base, and every group its file does not give stays that film's: the stock
 * result for a stock base (CARD_KEEP_*), the recipe's data for an added film. The matrix and chroma a file gives
 * are the X70's and are carried to the body through its base (CARD_BASES); the file's chroma order is CrCr, CrCb,
 * CbCr, CbCb, the recipe's CrCr, CbCb, CrCb, CbCr. Luma bands are the same encoding on every body. A card file's
 * tone curve is 28 points on nine segments of a 256-wide domain; the body's film curve is 31 knots on the stock
 * segments 3,3,4,5,6,6,6,7,6,6 of a 512-wide domain (the same breakpoints, the last segment split in two). The
 * curve is refitted when the film is published, as lib/films/picker/xpp/generate.py fits the X100VI curves (least squares
 * per segment, integer arithmetic). A file whose combined curve is an added film's own takes that film's channel
 * curves and Highlight/Shadow family too.
 *
 * Included by a body's film_cards_body_<body>.h, which cards.c includes. That header includes film_sims.h and the
 * body's film_body header, then defines:
 *   CARD_BASE, CARD_BASES, CARD_BASE_SHIFT   the per-base table lib/films/picker/xpp/generate.py writes (matrix, chroma)
 *   CARD_SET_BASE(recipe, base)              the recipe's slot, from the table's entry
 *   CARD_KEEP_MATRIX, _CHROMA, _CURVE, _LUMA the recipe's keep bits
 *   CARD_KNOTS                               the recipe's knot count (31) */
#ifndef FILM_CARDS_CHANNEL31_H
#define FILM_CARDS_CHANNEL31_H

typedef char card_curve_is_channel31[CARD_KNOTS == 31 ? 1 : -1];

#define FIRST_ADDED_SOURCE (FILM_SOURCE_COUNT - FILM_BODY_COUNT)   /* film_sources: the added films end the list */

extern volatile unsigned int film_card_refits;

/* refit: begin (xpp/tests/test_card_refit_xt3.py compiles this part on the host) */
#define SEGMENTS 10
static const unsigned char target_segments[SEGMENTS] = { 3, 3, 4, 5, 6, 6, 6, 7, 6, 6 };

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

/* The card file's curve at x (Q16 of its 256-wide domain), Q4: cubic Bezier pieces of the
 * given nine segment exponents, as the card curve record and generate.py's evaluate(). */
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

/* Least-squares cubic pieces on this body's ten segments, ends sampled from the source curve
 * (generate.py's fit_standard, with 64 samples per segment). The segments span 512, the source
 * 256: a point `start + width * s` of the body's domain is `(start + width * s) / 2` of the
 * source's, so Q16 of the source is (start << 15) + width * s with s in Q15. */
#define SAMPLES 64
static void refit(const unsigned char *exponents, const unsigned short *source, unsigned short *out)
{
    long long start = 0;
    unsigned int i, j;
    out[0] = clamp14((evaluate(exponents, source, 0) + 8) >> 4);
    for (i = 0; i < SEGMENTS; ++i) {
        long long width = 1ll << target_segments[i], aa = 0, ab = 0, bb = 0, ay = 0, by = 0, det, p0, p3;
        p0 = out[3 * i];
        p3 = clamp14((evaluate(exponents, source, (start + width) << 15) + 8) >> 4);
        for (j = 1; j <= SAMPLES; ++j) {
            long long s = (unsigned int)(j * 32768u) / (SAMPLES + 1), u = 32768 - s;
            long long a = (3 * u * u * s) >> 30, b = (3 * u * s * s) >> 30;     /* Q15 */
            long long y = evaluate(exponents, source, (start << 15) + width * s) -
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

static const unsigned char standard[9] = { 2, 2, 3, 4, 5, 5, 5, 6, 6 };

static int same_points(const unsigned short *a, const unsigned short *b)
{
    unsigned int i;
    for (i = 0; i < 28; ++i)
        if (a[i] != b[i]) return 0;
    return 1;
}

/* One coefficient of file * factor, size x size in row order (CARD_BASES), in the 13 bits
 * stock's rows have. */
static short carried(const short *file, const short *factor, unsigned int size, unsigned int row, unsigned int column)
{
    int sum = 1 << (CARD_BASE_SHIFT - 1);
    unsigned int k;

    for (k = 0; k < size; ++k)
        sum += file[row * size + k] * factor[k * size + column];
    sum >>= CARD_BASE_SHIFT;
    return (short)(sum < -4096 ? -4096 : sum > 4095 ? 4095 : sum);
}

static void convert(const struct film_user *film, film_body_recipe *out)
{
    static const unsigned char order[4] = { 0, 3, 1, 2 };      /* recipe place -> file place */
    const struct film_recipe *in = &film->recipe;
    const CARD_BASE *base = &CARD_BASES[film->base];
    const unsigned int given = film->authored_groups, stock_base = film->base < FIRST_ADDED_SOURCE;
    unsigned int i, j, standard_curve = 1, matched = 0;
    film_body_recipe r = { 0 };

    CARD_SET_BASE(&r, base);
    for (i = 0; i < 9; ++i)
        r.matrix[i] = given & FILM_AUTHORED_MATRIX ? carried(in->matrix, base->matrix, 3, i / 3, i % 3) : in->matrix[i];
    for (i = 0; i < 4; ++i)
        r.chroma[i] = given & FILM_AUTHORED_CHROMA ?
            carried(in->chroma, base->chroma, 2, order[i] / 2, order[i] % 2) : in->chroma[i];
    for (i = 0; i < 4; ++i)
        r.bounds[i] = in->bounds[i];
    for (i = 0; i < 5; ++i) {
        r.corrections[i] = in->corrections[i];
        r.gains[i] = in->gains[i];
        r.luma |= r.corrections[i] != 0 || r.gains[i] != 256;
    }
    if (stock_base)
        r.keep = (given & FILM_AUTHORED_MATRIX ? 0 : CARD_KEEP_MATRIX) |
                 (given & FILM_AUTHORED_CHROMA ? 0 : CARD_KEEP_CHROMA) |
                 (given & FILM_AUTHORED_LUMA ? 0 : CARD_KEEP_LUMA) |
                 (given & FILM_AUTHORED_CURVE ? 0 : CARD_KEEP_CURVE);
    if (!(r.keep & CARD_KEEP_CURVE)) {
        for (i = 0; i < 9; ++i) standard_curve &= in->segments[i] == standard[i];
        if (standard_curve)
            for (i = 0; i < FILM_BODY_COUNT && !matched; ++i)
                if (same_points(in->points, film_sources[FIRST_ADDED_SOURCE + i].points)) {
                    const film_body_recipe *f = &FILM_BODY_RECIPES[i];
                    r.highlight_family = f->highlight_family;
                    r.channels = f->channels;
                    for (j = 0; j < CARD_KNOTS; ++j) {
                        r.points[j] = f->points[j];
                        r.points2[j] = f->points2[j];
                        r.points3[j] = f->points3[j];
                    }
                    matched = 1;
                }
        if (!matched) {
            refit(in->segments, in->points, r.points);
            ++film_card_refits;
        }
    }
    *out = r;
}

#define FILM_BODY_CONVERT_FILM(film, out) convert(film, out)

#endif
