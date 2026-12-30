#ifndef FM_CUSTOM_SLOTS_EXR2_H
#define FM_CUSTOM_SLOTS_EXR2_H

#include "../../include/fm_custom_slots.h"
#include "custom_slots_exr2_target.generated.h"

/* The copy list and codes are the native representation. Recipe policy
 * translates names and mode-specific fields before writing these codes. */
/* Stock numbers its profiles banks first, then the live settings, so the live
 * profile's number is also the count of banks. The profile copy takes one more
 * number, the selector for whichever profile is in use. */
#define FM_CUSTOM_SLOTS_EXR2_LIVE ((int)CUSTOM_SLOTS_EXR2_CUSTOM_SLOT_LIVE_PROFILE)
#define FM_CUSTOM_SLOTS_EXR2_BANKS FM_CUSTOM_SLOTS_EXR2_LIVE
#define FM_CUSTOM_SLOTS_EXR2_CURRENT ((int)CUSTOM_SLOTS_EXR2_CUSTOM_SLOT_CURRENT_SELECTOR)

struct FM_CustomSlots *FM_CustomSlotsExr2(void);
const unsigned int *FM_CustomSlotsExr2Fields(unsigned int *);
bool FM_CustomSlotsExr2Carries(unsigned int setting);
int FM_CustomSlotsExr2ReadCode(unsigned int setting, unsigned int profile, bool defaults);
void FM_CustomSlotsExr2WriteCode(unsigned int setting, unsigned int profile, int value);
bool FM_CustomSlotsExr2Differs(unsigned int left, unsigned int right, bool defaults);

struct FM_CustomSlotsExr2Code { unsigned int setting; int value; };
enum FM_CustomSlotNative FM_CustomSlotsExr2Write(unsigned int bank, unsigned int selector,
    const struct FM_CustomSlotsExr2Code *, size_t count);
FM_CustomSlotIdentity FM_CustomSlotsExr2Recall(unsigned int bank, enum FM_CustomSlotOrigin);
void FM_CustomSlotsExr2RecallReady(FM_CustomSlotIdentity);

/* Checked by the X70 stock call chain. The link words include the stock
 * return instruction, before which the settings copy must have happened. */
struct FM_CustomSlotsExr2Origins {
    uintptr_t forward, copy, recall, save, edit, reset_edit, reset_all;
};

void FM_CustomSlotsExr2SetOrigins(const struct FM_CustomSlotsExr2Origins *);

/* Bank-side choice policy is provided by the settings owner. */
struct FM_CustomSlotsExr2Choices {
    const unsigned int *(*fields)(unsigned int *);
    int (*carries)(unsigned int);
    void (*legacy_copy)(int, int, int);
    void (*observe)(const struct FM_CustomSlotMoment *);
    void (*changed)(void);
};

void FM_CustomSlotsExr2BindChoices(const struct FM_CustomSlotsExr2Choices *);

#endif
