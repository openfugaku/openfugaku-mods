/* The stamp's inks on a color negative are constants; lib/film-negative's transform must give the same bytes. */
#include <assert.h>
#include <string.h>
#include "../stamp.c"
#include "fm_film_negative.h"
#include "fm_still_negative_tables.h"

static struct FM_Negative_tables tables;

static struct color negated(struct color c)
{
    unsigned int word = FM_Negative_word(&tables.chroma, c.y | c.y * 0x100u | c.cb * 0x10000u | c.cr * 0x1000000u);
    return (struct color){word & 255u, word >> 16 & 255u, word >> 24};
}

int main(void)
{
    static unsigned int plane[432][320];
    const struct stamp_target target = {(unsigned char *)plane, sizeof plane[0], 640, 432, 0, 0, 0};
    assert(!FM_StillBorderUnpackNegative(&tables));
    for (unsigned int style = 0; style < STAMP_STYLES; ++style) {
        struct look positive, negative;
        look_of(style, 0, &positive);
        look_of(style, 1, &negative);
        const struct color core = negated(positive.core), halo = negated(positive.halo);
        assert(!memcmp(&negative.core, &core, sizeof core));
        assert(!memcmp(&negative.halo, &halo, sizeof halo));
        assert(negative.glow == positive.glow);
    }
    struct stamp_box box;
    assert(!stamp_draw_on(&target, "'25 11 06", STAMP_ORANGE_LED, STAMP_RIGHT, 1, &box));
    return 0;
}
