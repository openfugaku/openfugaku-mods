#ifndef RECALL_STUBS_FM_CUSTOM_EXTRA_H
#define RECALL_STUBS_FM_CUSTOM_EXTRA_H

#include "fm_event.h"
#include <stdbool.h>

struct FM_CustomSettingRecalled { int slot; };
bool FM_CustomExtras_finishRecall(int slot, void (*work)(void));

#endif
