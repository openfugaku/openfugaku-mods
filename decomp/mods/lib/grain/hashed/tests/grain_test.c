#include <assert.h>
#include <string.h>
#include "fm_hashed_grain.h"

static int reference(FM_GrainLook look, unsigned int x, unsigned int y, int value)
{
    uint32_t h = ((x >> look.large) * 73856093u) ^ ((y >> look.large) * 19349663u) ^ look.seed;
    h ^= h >> 13;
    h *= 2654435761u;
    h ^= h >> 15;
    value += ((int)(h & 63) - 32) >> (look.strong ? 1 : 2);
    return value < 0 ? 0 : value > 255 ? 255 : value;
}

int main(void)
{
    for (unsigned int mode = 0; mode < 4; ++mode) {
        FM_GrainLook look = {.seed = 0xe3401b35u, .large = mode & 1, .strong = mode >= 2};
        for (unsigned int y = 0; y < 256; ++y) {
            uint8_t row[4 * 128 + 3];
            memset(row, (int)y, sizeof row);
            FM_Grain_row(look, row + 1, 128, y);
            for (unsigned int x = 0; x < 512; ++x) {
                int expected = x % 4 < 2 ? reference(look, x, y, y) : (int)y;
                assert(row[x + 1] == expected);
            }
            assert(row[0] == y && row[513] == y && row[514] == y);
        }
    }
    return 0;
}
