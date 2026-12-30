#include <stdbool.h>
#include "descriptor.h"
#include "stock_settings_xp5_ptp_image_size_target.generated.h"

extern bool FM_TetherEnabled(void) __attribute__((weak));

/* The X-T5 IMAGE SIZE row supplies the PTP header layout. The X-E5 builder
 * computes the default and current strings from its own size table and
 * never reads the donor record's factory string. */
static const struct fm_ptp_property_record image_size = {
    .property = 0x5003,
    .datatype = 0xffff,
    .access = 1,
    .form = 2,
    .setting = STOCK_SETTINGS_XP5_PTP_IMAGE_SIZE_PTP_IMAGE_SIZE_SETTING,
};

const struct fm_ptp_property_record *FM_StockSettingsXp5Ptp_missing(uint32_t property)
{
    return FM_TetherEnabled && property == image_size.property ? &image_size : 0;
}
