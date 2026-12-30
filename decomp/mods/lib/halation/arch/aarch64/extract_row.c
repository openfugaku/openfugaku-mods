/* Extraction of one sampled row over full cells in C, for bodies without
 * extract_row.S (AArch64) and for the host tests. Same contract and integer
 * definition as extract_row.S:
 *
 *   void x70_halo_extract_row(const unsigned int *row, unsigned int *sum_e,
 *                             unsigned int *sum_b, unsigned int cells,
 *                             unsigned int words, const unsigned int *table)
 *
 * Per word, both lumas look up table[Y]: the low half accumulates unchanged,
 * the high half weighted by the pair's chroma distance from neutral,
 * 256 - 2 * max(|Cb - 128|, |Cr - 128|), at least 64 (Q8). */
#include "x70_halation.h"

/* The packed plane is made up of 32-bit words. Access two at a time only
 * after aligning the address for a 64-bit load. */
typedef unsigned long long row_pair __attribute__((may_alias));

#if defined(__aarch64__) && defined(__clang__)
/* Stock firmware tasks may have live SIMD registers. */
#pragma clang attribute push(__attribute__((target("arch=armv8-a+nosimd+nofp"))), apply_to = function)
#endif

#if FM_HALATION_EVEN
#include "../../extract_cell.h"

void x70_halo_extract_row(const unsigned int *row, unsigned int *sum_e,
    unsigned int *sum_b, unsigned int cells, unsigned int words, const unsigned int *table)
{
    for (; cells; --cells, row += words) {
        unsigned int sum = cell_sum(row, words, table);
        *sum_e++ += sum >> 16;
        *sum_b++ += sum & 65535;
    }
}
#else
static inline unsigned int accumulate_word(unsigned int sum, unsigned int pixel,
    const unsigned int *table)
{
    unsigned int v0 = table[pixel & 255], v1 = table[(pixel >> 8) & 255];
    /* Below the highlight threshold, only the surround brightness is needed. */
    if ((v0 | v1) < 65536)
        return sum + v0 + v1;

    unsigned int cb = (pixel >> 16) & 255, cr = pixel >> 24;
    unsigned int a = cb > 128 ? cb - 128 : 128 - cb;
    unsigned int b = cr > 128 ? cr - 128 : 128 - cr;
    unsigned int weight = 256 - 2 * (a > b ? a : b);
    if (weight < 64) weight = 64;
    sum += (((v0 >> 16) * weight) >> 8) << 16 | (v0 & 65535);
    sum += (((v1 >> 16) * weight) >> 8) << 16 | (v1 & 65535);
    return sum;
}

void x70_halo_extract_row(const unsigned int *row, unsigned int *sum_e,
    unsigned int *sum_b, unsigned int cells, unsigned int words, const unsigned int *table)
{
    for (unsigned int x = 0; x < cells; ++x) {
        unsigned int sum = 0;
        unsigned int remaining = words;
        if (remaining && ((__UINTPTR_TYPE__)row & 7)) {
            sum = accumulate_word(sum, *row++, table);
            --remaining;
        }
        for (; remaining >= 2; remaining -= 2, row += 2) {
            row_pair pair = *(const row_pair *)row;
            sum = accumulate_word(sum, (unsigned int)pair, table);
            sum = accumulate_word(sum, (unsigned int)(pair >> 32), table);
        }
        if (remaining)
            sum = accumulate_word(sum, *row++, table);
        sum_e[x] += sum >> 16;
        sum_b[x] += sum & 65535;
    }
}
#endif

#if defined(__aarch64__) && defined(__clang__)
#pragma clang attribute pop
#endif
