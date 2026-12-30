#include <assert.h>
#include <stddef.h>
#include "fm_look_order.h"

/* A look placed between two others stays between them on every camera. */
int main(void)
{
    static const unsigned int looks[] = {
        FM_LOOK_FILM_TOE, FM_LOOK_FILM_TABLE, FM_LOOK_COLOR, FM_LOOK_GRADE, FM_LOOK_TONE, FM_LOOK_SMOOTH,
        FM_LOOK_TEXTURE, FM_LOOK_COLOR_SPACE, FM_LOOK_LOCAL_CONTRAST, FM_LOOK_ISP_PROBE, FM_LOOK_LIGHT,
        FM_LOOK_LIGHT_FALLBACK, FM_LOOK_DIFFUSION, FM_LOOK_LEAK, FM_LOOK_BORDER, FM_LOOK_STAMP,
        FM_LOOK_MATTE,
    };
    enum { COUNT = sizeof looks / sizeof *looks };
    _Static_assert(COUNT == FM_LOOK_ORDERS, "every look is listed");
    assert(looks[0]);
    for (size_t i = 1; i < COUNT; ++i)
        assert(looks[i - 1] < looks[i]);
    return 0;
}
