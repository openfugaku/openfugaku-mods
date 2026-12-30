/* Focus service extension: install and control the AF-C Phase-1 defocus scaling bypass. */
#ifndef FM_FOCUS_DEFOCUS_SCALE_H
#define FM_FOCUS_DEFOCUS_SCALE_H

#include <stdbool.h>
#include <stdint.h>

#include "fm_event.h"

/* An SD card bundle has the hooks in place and calls no start. The first
 * scaled read then asks once whether a feature wants the bypass: a subscriber
 * sets *wanted, borrowed until it returns. Without one the reads keep stock's
 * scale. A payload's start comes before its hooks, so it never asks. */
struct FM_FocusDefocusScaleAsked { bool *wanted; };
FM_EVENT(FM_FocusDefocusScaleAsked, FM_EVENT_TASK, "AF task", 0, 0);

int FM_FocusDefocusScale_start(uint32_t ticks, const void *services);
int FM_FocusDefocusScale_event(uint32_t id, uint32_t param, uint32_t ticks);
int FM_FocusDefocusScale_idle(uint32_t ticks);

#endif /* FM_FOCUS_DEFOCUS_SCALE_H */
