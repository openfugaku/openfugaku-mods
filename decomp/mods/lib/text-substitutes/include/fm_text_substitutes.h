/* Mod text in place of stock's. */
#pragma once
#include <stdint.h>

#include "fm_event.h"

/* The camera is looking up line `line` of stock text id. A subscriber that has
 * its own words for them sets *text to a UTF-16 string in storage that stays
 * valid. *text starts null, which keeps stock. A subscriber leaves other ids
 * alone. */
struct FM_StockTextAsked { uint64_t id; uint32_t line; const uint16_t **text; };
FM_EVENT(FM_StockTextAsked, FM_EVENT_TASK, "screen drawing", 0, 0);
