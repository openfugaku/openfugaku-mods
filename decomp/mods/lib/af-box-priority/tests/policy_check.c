#include "af_box_priority.h"

#include <stdio.h>

int main(void)
{
    int failures = 0;
    for (uint32_t mode = 0u; mode < 12u; ++mode) {
        const int supported = mode == 2u || mode == 3u || mode == 6u || mode == 7u;
        const uint32_t on = FM_AfBoxPriority_searchScale(1u, mode, 255u);
        const uint32_t off = FM_AfBoxPriority_searchScale(0u, mode, 30u);
        if (on != (supported ? 10u : 255u) || off != 30u) {
            fprintf(stderr, "area mode %u: on %u, off %u\n", (unsigned)mode, (unsigned)on, (unsigned)off);
            ++failures;
        }
    }
    return failures != 0;
}
