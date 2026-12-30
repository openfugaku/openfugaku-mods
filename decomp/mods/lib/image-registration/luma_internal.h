#ifndef IMAGE_REGISTRATION_LUMA_INTERNAL_H
#define IMAGE_REGISTRATION_LUMA_INTERNAL_H
#include "image_registration.h"

static inline int image_registration_luma_valid(const struct image_registration_luma *plane)
{
    uint64_t required;
    if (!plane || !plane->data || plane->width < 2 || plane->width > 16384 ||
        plane->height < 2 || plane->height > 16384 || plane->stride < plane->width)
        return 0;
    required = (uint64_t)(plane->height - 1) * plane->stride + plane->width;
    return required <= plane->bytes;
}
#endif
