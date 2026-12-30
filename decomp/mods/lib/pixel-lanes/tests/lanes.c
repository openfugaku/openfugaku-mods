/* Every operation on the numbers at the ends of its lanes, against plain arithmetic. */
#include "fm_pixel_lanes.h"
#include <assert.h>

int main(void)
{
    static const unsigned int lane[] = {0, 1, 0x7f, 0xff, 0x100, 0x7fff, 0x8000, 0x8001, 0xff80, 0xffff};
    unsigned int i, j, k, l, n = sizeof lane / sizeof *lane;
    for (i = 0; i < n; ++i)
        for (j = 0; j < n; ++j) {
            unsigned int a = lane[i] | lane[j] << 16;
            long long low = (short)lane[i], high = (short)lane[j];
            assert(add_squares(a, 5u) == (unsigned int)(low * low + high * high + 5));
            assert(add_bytes(a, 0x30007u) == ((lane[i] & 0xffu) + (lane[i] >> 8) + 7u) + (((lane[j] & 0xffu) + (lane[j] >> 8) + 3u) << 16));
            for (k = 0; k < n; ++k)
                for (l = 0; l < n; ++l) {
                    unsigned int b = lane[k] | lane[l] << 16;
                    assert(sub16(a, b) == (((lane[i] - lane[k]) & 0xffffu) | (lane[j] - lane[l]) << 16));
                    assert(pack(a, b) == (lane[i] | lane[k] << 16));
                }
        }
    return 0;
}
