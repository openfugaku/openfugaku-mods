#include "fm_raw_crop.h"
#include <assert.h>
#include <stdio.h>

static void test_turn_rect(void)
{
    static const struct { struct FM_RawDevelopCrop viewed, source; } cases[4] = {
        {{1000, 2500, 4000, 3000}, {1000, 2500, 4000, 3000}},
        {{1000, 2500, 4000, 3000}, {2500, 5000, 3000, 4000}},
        {{1000, 2500, 4000, 3000}, {5000, 4500, 4000, 3000}},
        {{1000, 2500, 4000, 3000}, {4500, 1000, 3000, 4000}},
    };
    struct FM_RawDevelopCrop out, back;
    for (unsigned q = 0; q < 4; ++q) {
        assert(FM_RawDevelop_turnRect(&cases[q].viewed, q, &out));
        assert(out.x == cases[q].source.x && out.y == cases[q].source.y &&
               out.w == cases[q].source.w && out.h == cases[q].source.h);
        /* Map back with the inverse turn. */
        assert(FM_RawDevelop_turnRect(&out, (4u - q) & 3u, &back));
        assert(back.x == cases[q].viewed.x && back.y == cases[q].viewed.y &&
               back.w == cases[q].viewed.w && back.h == cases[q].viewed.h);
    }
    /* Every rectangle maps back exactly from all four turned frames. */
    static const struct FM_RawDevelopCrop rects[] = {
        {0, 0, 10000, 10000},
        {0, 1667, 10000, 6666},
        {1667, 0, 6667, 10000},
        {123, 4567, 2000, 3333},
        {9000, 0, 1000, 10000},
    };
    for (unsigned i = 0; i < sizeof rects / sizeof *rects; ++i)
        for (unsigned q = 0; q < 4; ++q) {
            assert(FM_RawDevelop_turnRect(&rects[i], q, &out));
            assert(out.w && out.h && (unsigned)out.x + out.w <= 10000u &&
                   (unsigned)out.y + out.h <= 10000u);
            assert(FM_RawDevelop_turnRect(&out, (4u - q) & 3u, &back));
            assert(back.x == rects[i].x && back.y == rects[i].y &&
                   back.w == rects[i].w && back.h == rects[i].h);
        }
    /* The full frame is invariant. */
    struct FM_RawDevelopCrop full = {0, 0, 10000, 10000};
    for (unsigned q = 0; q < 4; ++q) {
        assert(FM_RawDevelop_turnRect(&full, q, &out));
        assert(out.x == 0 && out.y == 0 && out.w == 10000 && out.h == 10000);
    }
    /* Invalid input is refused and leaves the output untouched. */
    struct FM_RawDevelopCrop bad = {1234, 2345, 3456, 4567};
    out = (struct FM_RawDevelopCrop){7, 8, 9, 10};
    assert(!FM_RawDevelop_turnRect(0, 0, &out));
    assert(!FM_RawDevelop_turnRect(&bad, 0, 0));
    bad = (struct FM_RawDevelopCrop){0, 0, 0, 10000};
    assert(!FM_RawDevelop_turnRect(&bad, 0, &out));
    bad = (struct FM_RawDevelopCrop){0, 0, 10000, 0};
    assert(!FM_RawDevelop_turnRect(&bad, 0, &out));
    bad = (struct FM_RawDevelopCrop){9000, 0, 1001, 10000};
    assert(!FM_RawDevelop_turnRect(&bad, 0, &out));
    bad = (struct FM_RawDevelopCrop){0, 9000, 10000, 1001};
    assert(!FM_RawDevelop_turnRect(&bad, 0, &out));
    bad = (struct FM_RawDevelopCrop){10000, 0, 1, 1};
    assert(!FM_RawDevelop_turnRect(&bad, 0, &out));
    assert(out.x == 7 && out.y == 8 && out.w == 9 && out.h == 10);
}

static void test_turn_orientation(void)
{
    static const unsigned char expect[8][4] = {
        {1, 6, 3, 8},
        {2, 7, 4, 5},
        {3, 8, 1, 6},
        {4, 5, 2, 7},
        {5, 2, 7, 4},
        {6, 3, 8, 1},
        {7, 4, 5, 2},
        {8, 1, 6, 3},
    };
    for (unsigned own = 1; own <= 8; ++own) {
        for (unsigned q = 0; q < 4; ++q) {
            const unsigned got = FM_RawDevelop_turnOrientation(own, q);
            assert(got == expect[own - 1][q]);
            /* Turning back by 4-q restores the own orientation. */
            assert(FM_RawDevelop_turnOrientation(got, (4u - q) & 3u) == own);
            /* Four quarter turns are identity. */
            assert(FM_RawDevelop_turnOrientation(own, q + 4) == expect[own - 1][q]);
        }
    }
    assert(FM_RawDevelop_turnOrientation(0, 0) == 0);
    assert(FM_RawDevelop_turnOrientation(9, 1) == 0);
    for (unsigned own = 1; own <= 8; ++own)
        assert(FM_RawDevelop_turnMirrorVertical(own) == ((own >= 5) ? 1 : 0));
    assert(FM_RawDevelop_turnMirrorVertical(0) == 0);
    assert(FM_RawDevelop_turnMirrorVertical(9) == 0);
}

int main(void)
{
    test_turn_rect();
    test_turn_orientation();
    puts("raw-develop-turn ok");
    return 0;
}
