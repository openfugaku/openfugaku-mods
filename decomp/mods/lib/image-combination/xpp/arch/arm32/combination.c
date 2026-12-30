/* Both jobs on the calling core: start does the whole job, poll and wait only report it. */
#include <arm_neon.h>
#include <stdint.h>
#include "fm_caches.h"
#include "../../../include/fm_image_combination_platform.h"

#define STRIP 256u /* pixels whose weights are made at once, a multiple of 16 */
#define SCALE FM_IMAGE_COMBINATION_MASK_SCALE

static unsigned int done; /* a job was started and its end not told */

static unsigned char *claim(const void *memory, unsigned int bytes)
{
    /* rows that start or end inside a line share it with other rows of the same picture, which nobody writes now */
    return FM_Caches_claim((void *)(uintptr_t)memory, bytes, FM_CACHES_NONE);
}

static int finish(const void *output, unsigned int bytes)
{
    if (!FM_Caches_transfer(output, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE))
        return FM_IMAGE_COMBINATION_REFUSED;
    done = 1;
    return FM_IMAGE_COMBINATION_OK;
}

int FM_ImageCombinationPlatform_start(const struct FM_ImageCombination *job)
{
    const unsigned char *in[FM_IMAGE_COMBINATION_SOURCES];
    unsigned char *output;
    unsigned int i, y, x;
    if (done)
        return FM_IMAGE_COMBINATION_BUSY;
    for (i = 0; i < job->count; ++i)
        if (!(in[i] = claim(job->sources[i].pixels, job->sources[i].pitch * job->rows)))
            return FM_IMAGE_COMBINATION_REFUSED;
    if (!(output = claim(job->output, job->output_pitch * job->rows)))
        return FM_IMAGE_COMBINATION_REFUSED;
    for (y = 0; y < job->rows; ++y) {
        for (x = 0; x + 8u <= job->row_bytes; x += 8u) {
            int32x4_t low = vdupq_n_s32(0), high = low;
            for (i = 0; i < job->count; ++i) {
                const int16x8_t eight = vreinterpretq_s16_u16(vmovl_u8(vld1_u8(in[i] + x)));
                const int16x4_t weight = vdup_n_s16((short)job->sources[i].weight);
                low = vmlal_s16(low, vget_low_s16(eight), weight);
                high = vmlal_s16(high, vget_high_s16(eight), weight);
            }
            vst1_u8(output + x, vqmovn_u16(vcombine_u16(vqrshrun_n_s32(low, 8), vqrshrun_n_s32(high, 8))));
        }
        for (; x < job->row_bytes; ++x) {
            unsigned char bytes[FM_IMAGE_COMBINATION_SOURCES];
            int weights[FM_IMAGE_COMBINATION_SOURCES];
            for (i = 0; i < job->count; ++i)
                bytes[i] = in[i][x], weights[i] = job->sources[i].weight;
            output[x] = FM_ImageCombination_byte(bytes, weights, job->count);
        }
        for (i = 0; i < job->count; ++i)
            in[i] += job->sources[i].pitch;
        output += job->output_pitch;
    }
    return finish(job->output, job->output_pitch * job->rows);
}

/* `count` pixels' weights from a row of the mask, read between its bytes, with one byte past them. 1 when any is not 0. */
static int weights_across(const unsigned char *mask, unsigned char *out, unsigned int count)
{
    unsigned int any = 0, i;
    for (i = 0; i < count / SCALE; ++i) {
        const unsigned int a = mask[i], b = mask[i + 1u];
        any |= a | b;
        out[0] = (unsigned char)a;
        out[1] = (unsigned char)((3u * a + b) / 4u);
        out[2] = (unsigned char)((a + b) / 2u);
        out[3] = (unsigned char)((a + 3u * b) / 4u);
        out += SCALE;
    }
    return any != 0;
}

/* base += (picture - base) * weight / 256, rounded, over eight bytes. */
static uint8x8_t blend(uint8x8_t base, uint8x8_t picture, uint8x8_t weight)
{
    return vrshrn_n_u16(vaddw_u8(vmlal_u8(vmull_u8(base, vmvn_u8(weight)), picture, weight), base), 8);
}

static void blend_row(unsigned char *base, const unsigned char *picture, const unsigned char *top, const unsigned char *bottom,
                      unsigned int down, unsigned int count)
{
    const uint8x8_t upper = vdup_n_u8((unsigned char)(SCALE - down)), lower = vdup_n_u8((unsigned char)down);
    unsigned int x;
    for (x = 0; x < count; x += 16u, base += 32, picture += 32) {
        const uint8x16_t a = vld1q_u8(top + x), b = vld1q_u8(bottom + x);
        const uint8x16_t w = vcombine_u8(vshrn_n_u16(vmlal_u8(vmull_u8(vget_low_u8(a), upper), vget_low_u8(b), lower), 2),
                                         vshrn_n_u16(vmlal_u8(vmull_u8(vget_high_u8(a), upper), vget_high_u8(b), lower), 2));
        /* a word's two luma weights, then its first one twice for the chroma */
        const uint8x16_t first = vtrnq_u8(w, w).val[0];
        const uint16x8x2_t words = vzipq_u16(vreinterpretq_u16_u8(w), vreinterpretq_u16_u8(first));
        unsigned int half;
        __builtin_prefetch(base + 128);
        __builtin_prefetch(picture + 128);
        for (half = 0; half < 2u; ++half) {
            const uint8x16_t weight = vreinterpretq_u8_u16(words.val[half]), old = vld1q_u8(base + 16u * half);
            const uint8x16_t new = vld1q_u8(picture + 16u * half);
            vst1q_u8(base + 16u * half, vcombine_u8(blend(vget_low_u8(old), vget_low_u8(new), vget_low_u8(weight)),
                                                    blend(vget_high_u8(old), vget_high_u8(new), vget_high_u8(weight))));
        }
    }
}

int FM_ImageCombinationPlatform_startBlend(const struct FM_ImageCombinationBlend *job)
{
    static unsigned char weights[2][STRIP] __attribute__((aligned(16)));
    const unsigned int width = job->row_bytes / 2u, bytes = job->pitch * job->rows;
    const unsigned char *picture, *mask;
    unsigned char *base;
    unsigned int y, x, down;
    if (done)
        return FM_IMAGE_COMBINATION_BUSY;
    base = claim(job->base, bytes);
    picture = claim(job->picture, bytes);
    mask = claim(job->mask, job->mask_pitch * (job->rows / SCALE + 1u));
    if (!base || !picture || !mask)
        return FM_IMAGE_COMBINATION_REFUSED;
    for (y = 0; y < job->rows; y += SCALE, mask += job->mask_pitch) {
        for (x = 0; x < width; x += STRIP) {
            const unsigned int count = width - x < STRIP ? width - x : STRIP;
            const int upper = weights_across(mask + x / SCALE, weights[0], count);
            if (!(weights_across(mask + job->mask_pitch + x / SCALE, weights[1], count) | upper))
                continue; /* the base stays */
            for (down = 0; down < SCALE; ++down)
                blend_row(base + (y + down) * job->pitch + x * 2u, picture + (y + down) * job->pitch + x * 2u, weights[0],
                          weights[1], down, count);
        }
    }
    return finish(job->base, bytes);
}

int FM_ImageCombinationPlatform_poll(void)
{
    if (!done)
        return FM_IMAGE_COMBINATION_IDLE;
    done = 0;
    return FM_IMAGE_COMBINATION_OK;
}

int FM_ImageCombinationPlatform_wait(unsigned int milliseconds)
{
    (void)milliseconds;
    return FM_ImageCombinationPlatform_poll();
}
