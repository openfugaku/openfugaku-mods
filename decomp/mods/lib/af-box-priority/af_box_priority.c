#include "af_box_priority.h"

uint32_t FM_AfBoxPriority_searchScale(uint32_t enabled, uint32_t area_mode, uint32_t stock_scale)
{
    if (enabled == 0u)
        return stock_scale;
    switch (area_mode) {
    case FM_AF_BOX_AREA_POINT_AFS:
    case FM_AF_BOX_AREA_ZONE_AFS:
    case FM_AF_BOX_AREA_POINT_AFC:
    case FM_AF_BOX_AREA_ZONE_AFC:
        return FM_AF_BOX_SCALE_EXACT;
    default:
        return stock_scale;
    }
}
