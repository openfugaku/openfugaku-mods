#pragma GCC target("general-regs-only")

#include "profile.h"
#include "x70mod.h"

extern const volatile unsigned char ui_capture_state;
extern volatile unsigned int kernel_tick_count;

X70_SHARED struct FM_Lv3dProfile FM_Lv3dProfile;

static void save_reject(volatile struct FM_Lv3dReject *record, unsigned int unit,
                        unsigned int address, const struct FM_XppLiveViewFrame *desc)
{
    record->unit = unit;
    record->address = address;
    record->capture = ui_capture_state;
    record->tick = kernel_tick_count;
    const unsigned char *bytes = (const unsigned char *)desc;
    for (unsigned int i = 0; i < sizeof *desc; ++i)
        record->descriptor[i] = bytes[i];
}

static void record_reject(unsigned int reason, unsigned int unit, unsigned int address,
                          const struct FM_XppLiveViewFrame *desc)
{
    static unsigned int have_first;
    if (!have_first) {
        save_reject(&FM_Lv3dProfile.first_rejected, unit, address, desc);
        have_first = 1;
    }
    save_reject(&FM_Lv3dProfile.latest_rejected, unit, address, desc);
    ++FM_Lv3dProfile.rejected[reason];
}

void (*const FM_Lv3dRecordReject)(unsigned int, unsigned int, unsigned int,
                                 const struct FM_XppLiveViewFrame *) = record_reject;
