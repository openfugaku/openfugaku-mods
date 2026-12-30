#include "fm_raw_crop.h"
#include <assert.h>
#include <stdio.h>

static void test_uncropped_and_invalid(void)
{
    struct FM_RawDevelopCropRect rect;
    struct FM_RawDevelopCrop crop = {0, 0, 10000, 10000};
    assert(!FM_RawDevelop_cropRect(0, 6000, 4000, &rect));
    assert(!FM_RawDevelop_cropRect(&crop, 6000, 4000, 0));
    assert(!FM_RawDevelop_cropRect(&crop, 0, 4000, &rect));
    assert(!FM_RawDevelop_cropRect(&crop, 6000, 0, &rect));
    assert(!FM_RawDevelop_cropRect(&crop, 6000, 4000, &rect));
    crop = (struct FM_RawDevelopCrop){0, 0, 5000, 0};
    assert(!FM_RawDevelop_cropRect(&crop, 6000, 4000, &rect));
    crop = (struct FM_RawDevelopCrop){6000, 0, 5000, 1000};
    assert(!FM_RawDevelop_cropRect(&crop, 6000, 4000, &rect));
    crop = (struct FM_RawDevelopCrop){0, 6000, 1000, 5000};
    assert(!FM_RawDevelop_cropRect(&crop, 6000, 4000, &rect));
    crop = (struct FM_RawDevelopCrop){10000, 0, 1, 1};
    assert(!FM_RawDevelop_cropRect(&crop, 6000, 4000, &rect));
}

static void test_requested_rectangle(void)
{
    struct FM_RawDevelopCropRect rect;
    struct FM_RawDevelopCrop crop = {1000, 1000, 6000, 5000};
    assert(FM_RawDevelop_cropRect(&crop, 6000, 4000, &rect));
    assert(rect.x == 600 && rect.y == 400 && rect.w == 3600 && rect.h == 2000);
    assert(FM_RawDevelop_cropRect(&crop, 4240, 2832, &rect));
    assert(rect.x == 424 && rect.y == 282 && rect.w == 2544 && rect.h == 1416);
    assert(FM_RawDevelop_cropRect(&crop, 3008, 2000, &rect));
    assert(rect.x == 296 && rect.y == 200 && rect.w == 1808 && rect.h == 1000);
}

static void test_alignment_rounding(void)
{
    struct FM_RawDevelopCropRect rect;
    /* 600 raw left floors to 600; 401 raw top floors to 400; width 1995
     * rounds to 2000 (16); height 1333 rounds to 1336 (8). */
    struct FM_RawDevelopCrop crop = {1001, 1003, 3325, 3333};
    assert(FM_RawDevelop_cropRect(&crop, 6000, 4000, &rect));
    assert(rect.x == 600 && rect.y == 400 && rect.w == 2000 && rect.h == 1336);
    /* Width and height align before the right/bottom edge is clamped. */
    crop = (struct FM_RawDevelopCrop){9000, 9000, 1000, 1000};
    assert(FM_RawDevelop_cropRect(&crop, 6000, 4000, &rect));
    assert(rect.x == 5400 && rect.y == 3600 && rect.w == 592 && rect.h == 400);
    /* A tiny request rounds down to nothing and is uncropped. */
    crop = (struct FM_RawDevelopCrop){0, 0, 10, 10};
    assert(!FM_RawDevelop_cropRect(&crop, 6000, 4000, &rect));
}

int main(void)
{
    test_uncropped_and_invalid();
    test_requested_rectangle();
    test_alignment_rounding();
    puts("raw-develop-crop ok");
    return 0;
}
