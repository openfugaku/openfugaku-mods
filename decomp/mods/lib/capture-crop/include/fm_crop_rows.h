#ifndef FM_CROP_ROWS_H
#define FM_CROP_ROWS_H

#include <stdint.h>

/* Preflight before editing an existing JPEG header. */
static inline int FM_crop_rows_valid(unsigned int stride, unsigned int width,
                                     unsigned int input, unsigned int output)
{
    return width && width <= 16384 && !(width & 1) && stride >= width * 2 &&
           output && input <= 16384 && input > output && input <= 3 * output &&
           stride <= UINT32_MAX / input;
}

/* Strict-alignment targets otherwise issue four byte transfers per
 * packed pair. Specialize once per row, keeping alias-safe copies for
 * both the aligned camera planes and arbitrary pitched byte arrays. */
static inline __attribute__((always_inline)) void FM_crop_blend_row(
    uint8_t *dest, unsigned int width, const uint8_t *const rows[4],
    const unsigned int weights[4], unsigned int count, int aligned)
{
    for (unsigned int x = 0; x < width * 2; x += 4) {
        /* Each 16-bit lane holds at most 255*256 + 128. */
        uint32_t even = 0x00800080, odd = 0x00800080;
        for (unsigned int i = 0; i < count; ++i) {
            uint32_t pair;
            const uint8_t *src = rows[i] + x;
            if (aligned)
                src = __builtin_assume_aligned(src, 4);
            __builtin_memcpy(&pair, src, sizeof pair);
            even += (pair & 0x00ff00ff) * weights[i];
            odd += ((pair >> 8) & 0x00ff00ff) * weights[i];
        }
        uint32_t pair = ((even >> 8) & 0x00ff00ff) | (odd & 0xff00ff00);
        uint8_t *out = dest + x;
        if (aligned)
            out = __builtin_assume_aligned(out, 4);
        __builtin_memcpy(out, &pair, sizeof pair);
    }
}

/* In-place vertical area reduction for packed 4:2:2. The caller supplies
 * the first active byte and owns the coherent input window. Each output
 * row overwrites only samples already consumed. X-T20 and Xcape use Q8
 * coverage, with the final row absorbing the rounding remainder. */
static inline int FM_crop_reduce_rows(uint8_t *start, unsigned int stride, unsigned int width,
                                      unsigned int input, unsigned int output)
{
    if (!start || !FM_crop_rows_valid(stride, width, input, output))
        return 0;

    for (unsigned int y = 0; y < output; ++y) {
        unsigned int lo = y * input, hi = lo + input;
        unsigned int first = lo / output, last = (hi - 1) / output;
        /* At most four touched rows, including partial rows on both
         * sides when JPEG MCU alignment rounds the height down. */
        const uint8_t *rows[4];
        unsigned int weights[4], remaining = 256;
        for (unsigned int s = first; s <= last; ++s) {
            unsigned int a = s * output, b = a + output;
            unsigned int overlap = (hi < b ? hi : b) - (lo > a ? lo : a);
            unsigned int weight = (overlap * 256 + input / 2) / input;
            if (s == last || weight > remaining)
                weight = remaining;
            remaining -= weight;
            weights[s - first] = weight;
            rows[s - first] = start + s * stride;
        }

        uint8_t *dest = start + y * stride;
        if (((uintptr_t)start | stride) & 3)
            FM_crop_blend_row(dest, width, rows, weights, last - first + 1, 0);
        else
            FM_crop_blend_row(dest, width, rows, weights, last - first + 1, 1);
    }
    return 1;
}

#endif
