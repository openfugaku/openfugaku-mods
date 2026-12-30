#include "four_taps.h"

/* The picture is resampled along its rows first and then down its columns, four samples each
 * way. Both passes run in the picture's own memory: every row of it is read, along its length,
 * into a row of scratch memory before a finished row can replace it.
 *
 * The photo is the picture pulled toward one point, so rows below that point come from further
 * down and rows above it from further up. The rows are written outward from there, upward first. Four
 * source rows are held for each direction, because the first rows of each still need rows that the
 * other direction replaces. */

enum {
    MOST = 8,                               /* times smaller; the filter leaves false patterns well before */
};

struct ring {
    uint8_t *rows[MATTE_TAPS];  /* the source row y, resampled along its length, is in rows[y % MATTE_TAPS] */
    uint32_t first, end;        /* the source rows held */
};

struct work {
    uint32_t step;              /* source pixels per photo pixel across, 16.16 */
    uint8_t *luma_line;
    uint32_t *chroma_line;
    struct ring below, above;
    union matte_weights weights[MATTE_PHASES];
};

/* The cubic filters of Mitchell and Netravali with 2 C = 1 - B: B 0 keeps a picture that is
 * barely shrunk sharp, B 1 smooths one shrunk to under six tenths, which would show false
 * patterns otherwise. The distance and B are in 1/64. */
static int32_t kernel(uint32_t distance, int32_t b)
{
    int64_t x = distance, sum;
    if (distance < 64)
        sum = (576 - 6 * b) * x * x * x + (9 * b - 960) * x * x * 64 + (int64_t)(384 - 2 * b) * 262144;
    else if (distance < 128)
        sum = (2 * b - 192) * x * x * x + (960 - 9 * b) * x * x * 64 + (12 * b - 1536) * x * 4096 +
              (int64_t)(768 - 4 * b) * 262144;
    else
        return 0;
    return (int32_t)(sum >> 12);            /* 6 x 64 x 64 is one */
}

void FM_MatteFourTaps_weights(const struct FM_MatteInset *inset, union matte_weights weights[MATTE_PHASES])
{
    enum { ONE = 6 * 64 * 64 };
    /* Both directions scale by nearly the same factor; the wider step sets the filter. */
    const uint32_t across = matte_column_step(inset), down = (inset->picture.height << 16) / inset->photo.height;
    const uint32_t step = across > down ? across : down;
    int32_t b = step >= 65536 ? (int32_t)((step - 65536) / 768) : 0;     /* 0 at 1:1, 64 from 1.75:1 */
    if (b > 64)
        b = 64;
    for (uint32_t phase = 0; phase < MATTE_PHASES; ++phase) {
        const uint32_t distances[MATTE_TAPS] = {64 + phase, phase, 64 - phase, 128 - phase};
        int32_t left = MATTE_UNIT;
        for (unsigned int i = 0; i < MATTE_TAPS; ++i) {
            int32_t scaled = kernel(distances[i], b) * MATTE_UNIT;
            int32_t weight = scaled >= 0 ? (scaled + ONE / 2) / ONE : -((ONE / 2 - scaled) / ONE);
            weights[phase].each[i] = (int16_t)weight;
            left -= weight;
        }
        weights[phase].each[phase < MATTE_PHASES / 2 ? 1 : 2] += (int16_t)left;
    }
}

static inline uint32_t luma_at(const struct work *s, const uint8_t *luma, uint32_t at)
{
    const uint8_t *tap = luma + (at >> 16);
    const uint32_t *w = s->weights[at >> 10 & (MATTE_PHASES - 1)].pairs;
    uint32_t left = w[0], right = w[1];      /* two weights in each */
    return matte_byte(tap[0] * (int16_t)left + tap[1] * ((int32_t)left >> 16) + tap[2] * (int16_t)right +
                      tap[3] * ((int32_t)right >> 16) + MATTE_UNIT / 2);
}

/* A source row, resampled to the photo's width. */
static void resample_row(const struct FM_MatteInset *inset, const struct work *s, const uint32_t *restrict in,
                         uint32_t *restrict out)
{
    uint8_t *restrict luma = s->luma_line;
    uint32_t *restrict chroma = s->chroma_line;
    uint32_t pairs = inset->picture.width / 2, step = s->step;

    /* One sample before the row and two after it repeat its ends. */
    for (uint32_t i = 0; i < pairs; ++i) {
        uint32_t word = in[i];
        luma[2 * i + 1] = (uint8_t)word;
        luma[2 * i + 2] = (uint8_t)(word >> 8);
        chroma[i + 1] = (word >> 16 & 0xff) | (word >> 24) << 16;
    }
    luma[0] = luma[1];
    luma[2 * pairs + 1] = luma[2 * pairs + 2] = luma[2 * pairs];
    chroma[0] = chroma[1];
    chroma[pairs + 1] = chroma[pairs + 2] = chroma[pairs];

    uint32_t at = matte_center(0, step), pair_at = at;
    for (uint32_t i = 0; i < inset->photo.width / 2; ++i, pair_at += step) {
        uint32_t first = luma_at(s, luma, at), second = luma_at(s, luma, at + step);
        const uint32_t *tap = chroma + (pair_at >> 16);
        const int16_t *w = s->weights[pair_at >> 10 & (MATTE_PHASES - 1)].each;
        uint32_t color = matte_narrow(tap[0] * (uint32_t)w[0] + tap[1] * (uint32_t)w[1] + tap[2] * (uint32_t)w[2] +
                                      tap[3] * (uint32_t)w[3] + MATTE_NARROW_OFFSET);
        out[i] = first | second << 8 | color << 16 | (color >> 16) << 24;
        at += 2 * step;
    }
}

static uint32_t clamped(int32_t y, uint32_t end)
{
    return y < 0 ? 0 : (uint32_t)y >= end ? end - 1 : (uint32_t)y;
}

/* Makes the rows around photo row `row`'s place ready in its direction's scratch rows. */
static void hold(const struct FM_MatteInset *inset, const uint8_t *pixels, size_t pitch, void *scratch, unsigned int row)
{
    struct work *s = scratch;
    const struct FM_crop_rect *from = &inset->picture;
    const uint8_t *source = pixels + from->top * pitch + 2 * from->left;
    const bool upward = row < inset->up;
    struct ring *ring = upward ? &s->above : &s->below;
    int32_t place = (int32_t)(FM_Matte_insetSource(inset, row) >> 16);
    uint32_t first = clamped(place - 1, from->height), end = clamped(place + 2, from->height) + 1;
    uint32_t y = upward ? first : ring->end > first ? ring->end : first;
    const uint32_t stop = upward && ring->first < end ? ring->first : end;
    for (; y < stop; ++y)
        resample_row(inset, s, (const uint32_t *)(const void *)(source + y * pitch),
                     (uint32_t *)(void *)ring->rows[y % MATTE_TAPS]);
    ring->first = first;
    ring->end = end;
}

static void write_row(const struct FM_MatteInset *inset, void *scratch, unsigned int row, uint32_t *restrict out)
{
    const struct work *s = scratch;
    const struct ring *ring = row < inset->up ? &s->above : &s->below;
    uint32_t at = FM_Matte_insetSource(inset, row);
    int32_t place = (int32_t)(at >> 16);
    const int16_t *w = s->weights[at >> 10 & (MATTE_PHASES - 1)].each;
    const uint32_t *restrict taps[MATTE_TAPS];
    for (int i = 0; i < MATTE_TAPS; ++i)
        taps[i] = (const uint32_t *)(const void *)ring->rows[clamped(place - 1 + i, inset->picture.height) % MATTE_TAPS];
    const uint32_t *restrict a = taps[0], *restrict b = taps[1], *restrict c = taps[2], *restrict d = taps[3];
    uint32_t wa = (uint32_t)w[0], wb = (uint32_t)w[1], wc = (uint32_t)w[2], wd = (uint32_t)w[3];
    for (uint32_t i = 0; i < inset->photo.width / 2; ++i) {
        uint32_t p = a[i], q = b[i], r = c[i], t = d[i];
        uint32_t even = (p & MATTE_HALVES) * wa + (q & MATTE_HALVES) * wb + (r & MATTE_HALVES) * wc +
                        (t & MATTE_HALVES) * wd + MATTE_NARROW_OFFSET;
        uint32_t odd = (p >> 8 & MATTE_HALVES) * wa + (q >> 8 & MATTE_HALVES) * wb + (r >> 8 & MATTE_HALVES) * wc +
                       (t >> 8 & MATTE_HALVES) * wd + MATTE_NARROW_OFFSET;
        out[i] = matte_narrow(even) | matte_narrow(odd) << 8;
    }
}

static size_t luma_bytes(const struct FM_MatteInset *inset)
{
    return (inset->picture.width + 4 + 3) / 4 * 4;
}

static size_t chroma_bytes(const struct FM_MatteInset *inset)
{
    return (inset->picture.width / 2 + 4) * 4;
}

static bool near(const struct FM_crop_rect *rect)
{
    return rect->left + rect->width <= FM_MATTE_FOUR_TAPS_SIDE && rect->top + rect->height <= FM_MATTE_FOUR_TAPS_SIDE;
}

static size_t scratch_bytes(const struct FM_MatteInset *inset)
{
    if (!near(&inset->picture) || !near(&inset->window) || inset->picture.width / MOST >= inset->photo.width ||
        inset->picture.height / MOST >= inset->photo.height)
        return 0;
    return sizeof(struct work) + luma_bytes(inset) + chroma_bytes(inset) + 2 * MATTE_TAPS * 2 * inset->photo.width;
}

static void begin(const struct FM_MatteInset *inset, const uint8_t *pixels, size_t pitch, void *scratch)
{
    struct work *s = scratch;
    uint8_t *next = (uint8_t *)(s + 1);
    s->step = matte_column_step(inset);
    FM_MatteFourTaps_weights(inset, s->weights);
    s->chroma_line = (uint32_t *)(void *)next;
    next += chroma_bytes(inset);
    s->luma_line = next;
    next += luma_bytes(inset);
    for (unsigned int i = 0; i < MATTE_TAPS; ++i, next += 4 * inset->photo.width) {
        s->below.rows[i] = next;
        s->above.rows[i] = next + 2 * inset->photo.width;
    }
    s->below.first = s->below.end = 0;
    s->above.first = s->above.end = inset->picture.height;
    /* The first row downward reads one source row above its own place, which the first one upward replaces. */
    if (inset->down < inset->photo.height)
        hold(inset, pixels, pitch, scratch, inset->down);
}

const struct FM_MatteFilter FM_Matte_fourTaps = {scratch_bytes, begin, hold, write_row};
