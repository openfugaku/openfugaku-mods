#include <assert.h>

#include "fm_xp5_aspect_geometry.h"
#include "../popup_math.h"

static const struct FM_Xp5AspectPopupServices services = {.crop = FM_Xp5Aspect_crop};
static const struct FM_Xp5AspectPopupSize base = {
    .aspect = FM_STOCK_ASPECT_3_2, .width = 7728, .height = 5152,
};

static void check_crop(void)
{
    struct FM_Xp5AspectPopupSize size = {.aspect = FM_STOCK_ASPECT_65_24};
    uint32_t out[2];
    popup_crop(&services, &size, &base, out);
    assert(out[0] == 7728 && out[1] == 2856);

    size.aspect = FM_STOCK_ASPECT_7_6;
    size.width = 16;
    popup_crop(&services, &size, &base, out);
    assert(out[0] == 6000 && out[1] == 5152);

    size.width = 6016;
    size.height = 5120;
    popup_crop(&services, &size, &base, out);
    assert(out[0] == 6016 && out[1] == 5120);
}

static void check_bound(void)
{
    const uint32_t crop[2] = {7728, 2856};
    const uint32_t full[2] = {7728, 5152};
    const uint32_t empty[2] = {7728, 0};
    assert(popup_bound_count(9999, 100, &base, crop) == 180);
    assert(popup_bound_count(60, 100, &base, crop) == 60);
    assert(popup_bound_count(185, 100, &base, full) == 100);
    assert(popup_bound_count(9999, 0, &base, crop) == 0);
    assert(popup_bound_count(72, 100, &base, empty) == 72);
    assert(popup_bound_count(UINT32_MAX, UINT32_MAX, &base, crop) == UINT32_MAX);
}

static void check_format(uint32_t count, unsigned int digits, uint32_t expected_count,
                         unsigned int expected_width)
{
    unsigned int width;
    assert(popup_count_format(count, digits, &width) == expected_count);
    assert(width == expected_width);
}

int main(void)
{
    check_crop();
    check_bound();
    check_format(0, 4, 0, 1);
    check_format(9, 5, 9, 1);
    check_format(10, 4, 10, 2);
    check_format(999, 5, 999, 3);
    check_format(9999, 4, 9999, 4);
    check_format(10000, 4, 9999, 4);
    check_format(10000, 5, 10000, 5);
    check_format(99999, 5, 99999, 5);
    check_format(100000, 5, 99999, 5);
    check_format(UINT32_MAX, 5, 99999, 5);
    return 0;
}
