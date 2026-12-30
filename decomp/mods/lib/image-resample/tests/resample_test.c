#include "fm_image_resample.h"

#include <assert.h>

int main(void)
{
    /* 3x2 with a pitch of 4; the fourth column is never read. */
    const uint32_t source[8] = {1, 2, 3, 99, 4, 5, 6, 99};
    uint32_t same[6], wide[12], small[1], tall[4];
    unsigned int i;

    FM_ImageResample_nearest(same, 3, 3, 2, source, 4, 3, 2);
    for (i = 0; i < 3; ++i) assert(same[i] == source[i] && same[3 + i] == source[4 + i]);

    /* Doubling repeats each pixel. */
    FM_ImageResample_nearest(wide, 6, 6, 2, source, 4, 3, 2);
    assert(wide[0] == 1 && wide[1] == 1 && wide[2] == 2 && wide[5] == 3);
    assert(wide[6] == 4 && wide[11] == 6);

    /* One pixel takes the source's center. */
    FM_ImageResample_nearest(small, 1, 1, 1, source, 4, 3, 2);
    assert(small[0] == 5);

    /* A destination pitch wider than its width leaves the rest alone. */
    tall[1] = tall[3] = 77;
    FM_ImageResample_nearest(tall, 2, 1, 2, source, 4, 3, 2);
    assert(tall[0] == 2 && tall[2] == 5 && tall[1] == 77 && tall[3] == 77);
    return 0;
}
