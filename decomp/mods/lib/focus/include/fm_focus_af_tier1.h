/* Focus service extension: install and control XP5 Tier-1 AF-C overrides and rect deadband. */
#ifndef FM_FOCUS_AF_TIER1_H
#define FM_FOCUS_AF_TIER1_H

#include <stdint.h>

int FM_FocusAfTier1_start(uint32_t ticks, const void *services);
int FM_FocusAfTier1_event(uint32_t id, uint32_t param, uint32_t ticks);
int FM_FocusAfTier1_idle(uint32_t ticks);

#endif /* FM_FOCUS_AF_TIER1_H */
