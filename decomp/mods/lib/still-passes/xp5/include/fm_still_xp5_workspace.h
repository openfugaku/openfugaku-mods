#ifndef FM_STILL_XP5_WORKSPACE_H
#define FM_STILL_XP5_WORKSPACE_H

#include <stdint.h>

/* Attribute byte for a writable page, or 0x100 on translation failure. */
uint32_t FM_StillXP5WorkspaceAttribute(uintptr_t address);
uint64_t FM_StillXP5Frequency(void);
uint64_t FM_StillXP5Ticks(void);

#endif
