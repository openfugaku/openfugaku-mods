/* The picture resampled about its center on the calling core, by Catmull-Rom weights over four pixels, across and then
 * down, a strip of columns at a time: the four rows across that a row down needs stay in the cache. */
#include <arm_neon.h>
#include <stdint.h>
#include "fm_caches.h"
#include "../../../include/fm_image_scale_platform.h"

#define STRIP 256u  /* pixels, a multiple of 16 */
#define TAPS 4u
#define BEFORE 1    /* source pixels before the one a position lies in */
#define PHASES 64u
/* a strip's source pixels: at most 5/4 of it, the taps and an even start */
#define MOST (STRIP * 5u / 4u + 16u)

struct weights { short of[TAPS]; }; /* of 128 */
static struct weights table[PHASES];
static unsigned int across[TAPS][STRIP / 2u] __attribute__((aligned(16))); /* source row r at r % TAPS */
static unsigned char luma[MOST + 16u], chroma[2][MOST / 2u + 16u];

/* The four weights, whose sum is 128, at `phase` / 64 of the way from the second pixel to the third. */
static void prepare(void)
{
    unsigned int i;
    for (i = 0; i < PHASES; ++i) {
        int t = (int)i, one = (int)PHASES, sum;
        /* the first, last and third weight, times 2 * 64^3 */
        int a = -t * (one - t) * (one - t), d = -t * t * (one - t);
        int c = t * (one * one + 4 * one * t - 3 * t * t);
        struct weights w;
        w.of[0] = (short)((a - 2048) / 4096);
        w.of[3] = (short)((d - 2048) / 4096);
        w.of[2] = (short)((c + 2048) / 4096);
        sum = w.of[0] + w.of[2] + w.of[3];
        w.of[1] = (short)(128 - sum);
        table[i] = w;
    }
}

/* Where output sample `at` of `size` lies in the source, in 1/65536 of a sample. */
static int source_of(unsigned int at, unsigned int size, unsigned int scale)
{
    return ((int)size - 1) * 32768 + (2 * (int)at - ((int)size - 1)) * (int)scale * 8;
}

static int clamp(int value, int last) { return value < 0 ? 0 : value > last ? last : value; }

/* `count` samples of a row across, `step` bytes apart in `out`, from samples whose first is number `first` of the row. */
static void resample(const unsigned char *in, int first, unsigned char *out, unsigned int step, unsigned int count, int at, int by)
{
    const struct weights *const weights = table;
    in -= first + BEFORE;
    while (count--) {
        const unsigned char *p = in + (at >> 16);
        const short *w = weights[(unsigned int)at >> 10 & (PHASES - 1u)].of;
        int sum = p[0] * w[0] + p[1] * w[1] + p[2] * w[2] + p[3] * w[3];
        __asm__("usat %0, #8, %1, asr #7" : "=r"(sum) : "r"(sum + 64));
        *out = (unsigned char)sum;
        out += step;
        at += by;
    }
}

/* Pixels [from, from + count) of source row `row` across, as packed words. */
static void row_across(const struct FM_ImageScaleJob *job, const unsigned char *source, unsigned int row, unsigned int from,
                       unsigned int count, unsigned int *out)
{
    const int by = (int)job->scale * 16, last = (int)job->width / 2 - 1; /* 1/65536 of a sample for each one */
    const int at = source_of(from, job->width, job->scale), chroma_at = source_of(from / 2u, job->width / 2u, job->scale);
    /* whole words that hold every sample the taps read, luma's and chroma's */
    int first = (at >> 16) / 2 - 2, end = ((at + (int)count * by) >> 16) / 2 + 3, word;
    const unsigned int *in = (const unsigned int *)(source + row * job->pitch);
    unsigned char *y = luma, *cb = chroma[0], *cr = chroma[1];

    for (word = first; word < end;) {
        if (word >= 0 && word + 8 <= last + 1) {
            const uint8x8x4_t eight = vld4_u8((const unsigned char *)(in + word));
            const uint8x8x2_t pair = {{eight.val[0], eight.val[1]}};
            __builtin_prefetch(in + word + 32);
            vst2_u8(y, pair);
            vst1_u8(cb, eight.val[2]);
            vst1_u8(cr, eight.val[3]);
            y += 16, cb += 8, cr += 8, word += 8;
        } else {
            const unsigned char *at_edge = (const unsigned char *)(in + clamp(word, last));
            y[0] = at_edge[word > last];
            y[1] = at_edge[word >= 0];
            *cb = at_edge[2], *cr = at_edge[3];
            y += 2, ++cb, ++cr, ++word;
        }
    }
    resample(luma, 2 * first, (unsigned char *)out, 4u, count / 2u, at, 2 * by);
    resample(luma, 2 * first, (unsigned char *)out + 1, 4u, count / 2u, at + by, 2 * by);
    resample(chroma[0], first, (unsigned char *)out + 2, 4u, count / 2u, chroma_at, by);
    resample(chroma[1], first, (unsigned char *)out + 3, 4u, count / 2u, chroma_at, by);
}

/* `count` pixels, whole groups of 8, mixed from four rows across. */
static void mix_down(const unsigned char *const rows[TAPS], const struct weights *w, unsigned char *out, unsigned int count)
{
    const uint8x8_t outer = vdup_n_u8((unsigned char)-w->of[0]), last = vdup_n_u8((unsigned char)-w->of[3]);
    const uint8x8_t second = vdup_n_u8((unsigned char)w->of[1]), third = vdup_n_u8((unsigned char)w->of[2]);
    unsigned int i;
    for (i = 0; i < count * 2u; i += 16u) {
        const uint8x16_t a = vld1q_u8(rows[0] + i), b = vld1q_u8(rows[1] + i), c = vld1q_u8(rows[2] + i), d = vld1q_u8(rows[3] + i);
        const uint16x8_t low = vqsubq_u16(vmlal_u8(vmull_u8(vget_low_u8(b), second), vget_low_u8(c), third),
                                          vmlal_u8(vmull_u8(vget_low_u8(a), outer), vget_low_u8(d), last));
        const uint16x8_t high = vqsubq_u16(vmlal_u8(vmull_u8(vget_high_u8(b), second), vget_high_u8(c), third),
                                           vmlal_u8(vmull_u8(vget_high_u8(a), outer), vget_high_u8(d), last));
        vst1q_u8(out + i, vcombine_u8(vqrshrn_n_u16(low, 7), vqrshrn_n_u16(high, 7)));
    }
}

int FM_ImageScalePlatform_run(const struct FM_ImageScaleJob *job, unsigned int inset_x, unsigned int inset_y,
                              unsigned int milliseconds)
{
    const unsigned int bytes = job->pitch * job->height;
    const unsigned char *source = FM_Caches_claim((void *)(uintptr_t)job->source, bytes, FM_CACHES_NONE);
    unsigned char *output = FM_Caches_claim(job->output, bytes, FM_CACHES_NONE);
    unsigned int from, count, y, tap;
    (void)milliseconds; /* nothing to wait for */
    if (!source || !output)
        return 0;
    if (!table[0].of[1])
        prepare();
    for (from = inset_x; from < job->width - inset_x; from += count) {
        int held[TAPS] = {-1, -1, -1, -1};
        count = job->width - inset_x - from < STRIP ? job->width - inset_x - from : STRIP;
        for (y = inset_y; y < job->height - inset_y; ++y) {
            const int at = source_of(y, job->height, job->scale);
            const unsigned char *rows[TAPS];
            for (tap = 0; tap < TAPS; ++tap) {
                const int row = clamp((at >> 16) + (int)tap - BEFORE, (int)job->height - 1);
                if (held[row % (int)TAPS] != row) {
                    row_across(job, source, (unsigned int)row, from, count, across[row % (int)TAPS]);
                    held[row % (int)TAPS] = row;
                }
                rows[tap] = (const unsigned char *)across[row % (int)TAPS];
            }
            mix_down(rows, &table[(unsigned int)at >> 10 & (PHASES - 1u)], output + y * job->pitch + from * 2u, count);
        }
    }
    return FM_Caches_transfer(output, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
}
