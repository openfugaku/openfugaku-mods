#ifndef FM_CUSTOM_SLOTS_HOST_H
#define FM_CUSTOM_SLOTS_HOST_H

#include "../../include/fm_custom_slots_platform.h"

struct FM_CustomSlotsHost {
    struct FM_CustomSlots slots;
    struct FM_CustomSlotMoment events[64];
    size_t events_count, changed;
    struct FM_CustomSlotResult outcome;
    uint32_t banks[2][2], live[2], edit_opening[2];
    FM_CustomSlotStamp stamps[2];
    FM_CustomSlotBank selected, edited;
    struct FM_CustomSlotCount count;
    enum FM_CustomSlotNative next_native;
    enum FM_CustomSlotBeside next_beside;
};

bool FM_CustomSlotsHostInit(struct FM_CustomSlotsHost *, const struct FM_CustomSlotSubscriber *,
    size_t count, const struct FM_CustomSlotOverride *);

#endif
