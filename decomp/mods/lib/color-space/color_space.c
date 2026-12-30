/* sRGB <-> Adobe RGB on packed Y0 Y1 Cb Cr rasters; see include/x70_color_space.h. */
#include "x70_color_space.h"
#include "x70_color_space_tables.generated.h"
#include <stddef.h>

_Static_assert(offsetof(struct x70_color_space_tables, high) == offsetof(struct x70_color_space_tables, low) + 4096,
               "the row kernel reads low and high as one table");
_Static_assert(offsetof(struct x70_color_space_tables, low) == 12288 &&
               offsetof(struct x70_color_space_tables, matrix) == 20480 &&
               offsetof(struct x70_color_space_tables, chroma_round) == 20496 &&
               offsetof(struct x70_color_space_tables, dr) == 20500 &&
               offsetof(struct x70_color_space_tables, db) == 21524 &&
               offsetof(struct x70_color_space_tables, dg_cb) == 22548 &&
               offsetof(struct x70_color_space_tables, dg_cr) == 23572,
               "color_space_pairs.S reads the tables at these offsets");

static const unsigned short decode[X70_COLOR_SPACE_DIRECTIONS][256] = X70_COLOR_SPACE_DECODE;
static const short matrix[X70_COLOR_SPACE_DIRECTIONS][4] = X70_COLOR_SPACE_MATRIX;
static const unsigned short thresholds[X70_COLOR_SPACE_DIRECTIONS][255] = X70_COLOR_SPACE_THRESHOLDS;

/* Output code of linear Q16 in 0..65535. */
static inline int encode(const unsigned char *low, const unsigned char *high, int x)
{
    return x < 4096 ? low[x] : high[x >> 4];
}

int x70_color_space_prepare(unsigned int direction, struct x70_color_space_tables *t)
{
    const unsigned short *mid, *d;
    unsigned int x, k = 0;
    if (direction >= X70_COLOR_SPACE_DIRECTIONS)
        return -22;
    mid = thresholds[direction];
    d = decode[direction];
    for (x = 0; x < 4096; ++x) {
        while (k < 255 && mid[k] <= x)
            ++k;
        t->low[x] = (unsigned char)k;
    }
    for (k = 0, x = 0; x < 4096; ++x) {
        while (k < 255 && mid[k] <= x * 16u + 8u)
            ++k;
        t->high[x] = (unsigned char)k;
    }
    for (x = 0; x < 4096; ++x) {
        unsigned int i = x >> 4, next = i < 255 ? d[i + 1] : d[i];
        t->decode[x] = (unsigned short)(d[i] + (((int)(next - d[i]) * (int)(x & 15) + 8) >> 4));
        t->green[x] = (unsigned char)encode(t->low, t->high, t->decode[x]);
    }
    for (x = 0; x < 256; ++x) {
        int c = (int)x - 128;
        t->dr[x] = (91881 * c + 2048) >> 12;
        t->db[x] = (116130 * c + 2048) >> 12;
        t->dg_cb[x] = -22554 * c + 2048;
        t->dg_cr[x] = -46802 * c;
    }
    for (x = 0; x < 4; ++x)
        t->matrix[x] = matrix[direction][x];
    t->chroma_round = direction == X70_COLOR_SPACE_TO_SRGB ? 0 : 1 << 22;
    return 0;
}

/* 0..4095 (ARM USAT #12). */
static inline int clamp12(int v)
{
#if defined(__arm__)
    int out;
    __asm__("usat %0, #12, %1" : "=r"(out) : "r"(v));
    return out;
#else
    return v < 0 ? 0 : v > 4095 ? 4095 : v;
#endif
}

/* 0..255 (ARM USAT #8). */
static inline unsigned int clamp8(int v)
{
#if defined(__arm__)
    unsigned int out;
    __asm__("usat %0, #8, %1" : "=r"(out) : "r"(v));
    return out;
#else
    return v < 0 ? 0u : v > 255 ? 255u : (unsigned int)v;
#endif
}

/* 0..65535 (ARM USAT #16). */
static inline int clamp16(int v)
{
#if defined(__arm__)
    int out;
    __asm__("usat %0, #16, %1" : "=r"(out) : "r"(v));
    return out;
#else
    return v < 0 ? 0 : v > 65535 ? 65535 : v;
#endif
}

/* (v + 8192) >> 14 saturated to 0..65535 (ARM USAT #16 with ASR #14): a linear Q14 product to Q16. */
static inline int q14_to_q16(int v)
{
#if defined(__arm__)
    int out;
    __asm__("usat %0, #16, %1, asr #14" : "=r"(out) : "r"(v + 8192));
    return out;
#else
    return clamp16((v + 8192) >> 14);
#endif
}

/* The conversion's matrix, passed by value so the row loop keeps it in registers. */
struct matrix { int m0, m1, m2, m3; };

static inline __attribute__((always_inline)) int encoded(const unsigned char *__restrict code, int x)
{
    return x < 4096 ? code[x] : code[4096 + (x >> 4)];      /* low, then high (they are adjacent) */
}

/* One pixel of a pair at 1/16-code luma l with the pair's chroma offsets: its Y in Q16, R and B codes. G passes
 * through, so its code is the encoding of its own decode (prepare's green). */
static inline __attribute__((always_inline)) int pixel(const unsigned short *__restrict d,
                                                       const unsigned char *__restrict code, struct matrix m, int l,
                                                       int dr, int db, int dg, int *r, int *b)
{
    int lg = d[clamp12(l + dg)];
    int red = encoded(code, q14_to_q16(m.m0 * d[clamp12(l + dr)] + m.m1 * lg));
    int blue = encoded(code, q14_to_q16(m.m2 * lg + m.m3 * d[clamp12(l + db)]));
    int green = encoded(code, lg);
    *r = red;
    *b = blue;
    return 19595 * red + 38470 * green + 7471 * blue;
}

#if defined(__arm__)
/* color_space_pairs.S: one row, [words, end), end > words; the bytes of the loop below. */
void x70_color_space_pairs(const struct x70_color_space_tables *, unsigned int *words, const unsigned int *end);

void x70_color_space_rows(const struct x70_color_space_tables *t, unsigned char *rows, unsigned int pairs,
                          unsigned int count, unsigned int stride)
{
    if (pairs)
        for (; count; --count, rows += stride)
            x70_color_space_pairs(t, (unsigned int *)rows, (const unsigned int *)rows + pairs);
}
#else
void x70_color_space_rows(const struct x70_color_space_tables *t, unsigned char *rows, unsigned int pairs,
                          unsigned int count, unsigned int stride)
{
    const unsigned short *__restrict d = t->decode;
    const unsigned char *__restrict code = t->low;
    const int *__restrict tdr = t->dr, *__restrict tdb = t->db, *__restrict tgb = t->dg_cb, *__restrict tgr = t->dg_cr;
    const struct matrix m = {t->matrix[0], t->matrix[1], t->matrix[2], t->matrix[3]};
    const int half = t->chroma_round;
    for (; count; --count, rows += stride) {
        unsigned int *__restrict p = (unsigned int *)rows, *end = p + pairs;
        for (; p != end; ++p) {
            unsigned int w = *p, cb = w >> 16 & 0xffu, cr = w >> 24;
            int dr, db, dg, r0, b0, r1, b1, y0, y1, sb, sr;
            /* A gray pair (Cb = Cr = 128) has R = G = B in every pixel and stays gray, each luma through its decode and the encoding (green's entry); a
             * pair whose two lumas are equal converts one pixel. Both give the bytes of the full path. */
            if ((w >> 16) == 0x8080u) {
                *p = (unsigned int)encoded(code, d[(w & 0xffu) << 4]) |
                     (unsigned int)encoded(code, d[w >> 4 & 0xff0u]) << 8 | 0x80800000u;
                continue;
            }
            dr = tdr[cr];
            db = tdb[cb];
            dg = (tgb[cb] + tgr[cr]) >> 12;
            y0 = pixel(d, code, m, (int)(w & 0xffu) << 4, dr, db, dg, &r0, &b0);
            if (((w ^ w >> 8) & 0xffu) == 0) {
                y1 = y0;
                r1 = r0;
                b1 = b0;
            } else
                y1 = pixel(d, code, m, (int)(w >> 4 & 0xff0u), dr, db, dg, &r1, &b1);
            /* The pair's mean of (B - Y) / 1.772 and (R - Y) / 1.402: sums in Q8, scales Q14. Y is in range. */
            sb = (((b0 + b1) << 16) - y0 - y1 + 128) >> 8;
            sr = (((r0 + r1) << 16) - y0 - y1 + 128) >> 8;
            *p = (unsigned int)(y0 + 32768) >> 16 | ((unsigned int)(y1 + 32768) >> 16) << 8 |
                 clamp8(128 + ((sb * 9246 + half) >> 23)) << 16 | clamp8(128 + ((sr * 11686 + half) >> 23)) << 24;
        }
    }
}

#endif

unsigned int x70_color_space_word(const struct x70_color_space_tables *t, unsigned int word)
{
    x70_color_space_rows(t, (unsigned char *)&word, 1, 1, 4);
    return word;
}

/* The input encoding's decode at v (1/256 code, in range), linear between the codes: Q16. */
static int linear(const unsigned short *d, int v)
{
    int i = v >> 8;
    return i >= 255 ? d[255] : d[i] + ((((int)d[i + 1] - (int)d[i]) * (v & 255) + 128) >> 8);
}

/* The code (1/256) whose decode through d is x (Q16), linear between the codes. */
static int code_of(const unsigned short *d, int x)
{
    int low = 0, high = 255;
    while (high - low > 1) {
        int mid = (low + high) / 2;
        if (d[mid] <= x)
            low = mid;
        else
            high = mid;
    }
    if (x >= d[high])
        return high * 256;
    /* (x - d[low]) * 256 / (d[high] - d[low]), by halving: the library links without a divide. */
    {
        int span = d[high] - d[low], rest = (x - d[low]) * 256, part = 0, bit;
        for (bit = 128; bit; bit >>= 1)
            if (span * (part + bit) <= rest)
                part += bit;
        return low * 256 + part;
    }
}

static int clamp_code(int v)
{
    return v < 0 ? 0 : v > 65280 ? 65280 : v;
}

void x70_color_space_color(unsigned int direction, int ycc[3])
{
    const unsigned short *in = decode[direction], *out = decode[direction ^ 1u];
    const short *m = matrix[direction];
    int y = ycc[0], cb = ycc[1], cr = ycc[2];
    int g = linear(in, clamp_code(y - (int)((22554LL * cb + 46802LL * cr) >> 16)));
    int r = clamp16((m[0] * linear(in, clamp_code(y + (int)((91881LL * cr) >> 16))) + m[1] * g + 8192) >> 14);
    int b = clamp16((m[2] * g + m[3] * linear(in, clamp_code(y + (int)((116130LL * cb) >> 16))) + 8192) >> 14);
    /* The block's 8-bit chroma is truncated to sRGB (half a code lower on average) and rounded to Adobe RGB. */
    int bias = direction == X70_COLOR_SPACE_TO_SRGB ? 128 : 0;
    r = code_of(out, r);
    g = code_of(out, g);
    b = code_of(out, b);
    y = (int)((19595u * (unsigned int)r + 38470u * (unsigned int)g + 7471u * (unsigned int)b + 32768u) >> 16);
    ycc[0] = y;
    ycc[1] = (((b - y) * 9246 + 8192) >> 14) - bias;
    ycc[2] = (((r - y) * 11686 + 8192) >> 14) - bias;
}
