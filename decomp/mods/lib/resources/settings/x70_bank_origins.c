#include "fm_custom_slots_exr2.h"
#include "fm_event.h"

extern const struct FM_CustomSlotsExr2Origins FM_CustomSlotsExr2OriginSites;

static void configure_banks(void)
{
    FM_CustomSlotsExr2SetOrigins(&FM_CustomSlotsExr2OriginSites);
}
FM_ON(FM_BootScreenOn, configure_banks);
