#ifndef FM_STILL_PAGES_H
#define FM_STILL_PAGES_H

#include <stdbool.h>
#include <stdint.h>

uint64_t FM_StillXP5TranslateWritable(uintptr_t address);
bool FM_StillXP5PageHasAttribute(uintptr_t address, uint8_t attribute);

#endif
