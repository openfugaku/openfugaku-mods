#include "fm_band_plan.h"

#include <stdint.h>

#define LINE 32u

int FM_band_one_row_a_line(const void *address, unsigned int stride, unsigned int row_bytes,
                           unsigned int height)
{
    unsigned int row, a;
    for (row = 0; row < 8 && row + 1 < height; ++row) {
        a = (unsigned int)(uintptr_t)address + row * stride;
        if (a + row_bytes > ((a + stride) & ~(LINE - 1)))
            return 0;
    }
    return 1;
}

unsigned int FM_band_choose_in_place(const void *address, unsigned int stride, unsigned int row_bytes,
                                     unsigned int height, unsigned int runs, unsigned int alternate)
{
    unsigned int own_lines = (unsigned int)FM_band_one_row_a_line(address, stride, row_bytes, height);
    if (!alternate)
        return own_lines;
    return own_lines && !(runs / alternate & 1u);
}
