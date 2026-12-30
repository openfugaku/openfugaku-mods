#ifndef FOCAL_LINK_CHIP_H
#define FOCAL_LINK_CHIP_H
#include "clay.h"
#include <stdint.h>
struct Focal_LinkChipStyle {
    Clay_Color background, ink, chevron;
    float height, radius, padding_x, gap;
    uint16_t font_size;
};
float Focal_LinkChip_width(const char *label, unsigned int icon,
                           const struct Focal_LinkChipStyle *style);
void Focal_LinkChip(Clay_ElementId id, const char *label, unsigned int icon,
                    const struct Focal_LinkChipStyle *style);
#endif
