#ifndef FM_XP5_ASPECT_POPUP_MATH_H
#define FM_XP5_ASPECT_POPUP_MATH_H

#include "fm_xp5_aspect_popup.h"
/* Stock IMAGE SIZE aspect columns and key stride. */
enum {
    POPUP_ASPECT_65_24 = 4,
    POPUP_ASPECT_7_6 = 6,
    POPUP_SIZE_COUNT = 3,
    POPUP_KEY_STRIDE = 9,
};

static inline void popup_crop(const struct FM_Xp5AspectPopupServices *services,
                              const struct FM_Xp5AspectPopupSize *size,
                              const struct FM_Xp5AspectPopupSize *base, uint32_t out[2])
{
    if (size->width && size->height) {
        out[0] = size->width;
        out[1] = size->height;
        return;
    }

    /* The size table can still hold stock's zero dimensions when opened. */
    const unsigned short ratio[2] = {
        size->aspect == POPUP_ASPECT_65_24 ? 65 : 7,
        size->aspect == POPUP_ASPECT_65_24 ? 24 : 6,
    };
    const uint32_t full[2] = {base->width, base->height};
    services->crop(ratio, full, out);
}

static inline uint32_t popup_bound_count(uint32_t count, uint32_t full_count,
                                         const struct FM_Xp5AspectPopupSize *base,
                                         const uint32_t dimensions[2])
{
    const uint64_t area = (uint64_t)dimensions[0] * dimensions[1];
    if (area == 0)
        return count;
    const uint64_t limit = (uint64_t)full_count * base->width * base->height / area;
    return count > limit ? (uint32_t)limit : count;
}

static inline uint32_t popup_count_format(uint32_t count, unsigned int digits,
                                          unsigned int *width)
{
    const uint32_t maximum = digits == 4 ? 9999 : 99999;
    if (count > maximum)
        count = maximum;
    *width = 1;
    for (uint32_t remaining = count; remaining >= 10; remaining /= 10)
        ++*width;
    return count;
}

#endif
