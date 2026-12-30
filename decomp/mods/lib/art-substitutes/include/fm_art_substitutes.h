/* Mod artwork in place of stock's. */
#pragma once
#include <stdint.h>

#include "fm_event.h"

/* The camera is looking up the artwork of stock id. A subscriber that has its
 * own picture for the id sets *art to it, in the format stock draws (GVFF on
 * X-Processor 5), in storage that stays valid. *art starts null, which keeps
 * stock. A subscriber leaves other ids alone. */
struct FM_StockArtAsked { uint64_t id; const void **art; };
FM_EVENT(FM_StockArtAsked, FM_EVENT_TASK, "screen drawing", 0, 0);
