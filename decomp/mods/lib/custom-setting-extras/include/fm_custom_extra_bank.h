/* Bank identity operations for mod-owned custom setting values. */
#ifndef FM_CUSTOM_EXTRA_BANK_H
#define FM_CUSTOM_EXTRA_BANK_H

#include "fm_custom_slots.h"

enum FM_CustomSlotBeside FM_CustomExtrasBeside(FM_CustomSlotIdentity);
bool FM_CustomExtrasReassociate(FM_CustomSlotBank bank, const char *key, FM_CustomSlotStamp verified);

#endif
