/* Movie frame sizes stock playback does not know. */
#pragma once

/* The 3:2 open-gate movie sizes, shared by the recording feature and the
 * X-Processor 5 movie class rows. */
#define FM_PLAY_SIZE_31K_WIDTH 3120
#define FM_PLAY_SIZE_31K_HEIGHT 2080
#define FM_PLAY_SIZE_3K_WIDTH 3072
#define FM_PLAY_SIZE_3K_HEIGHT 2048
#define FM_PLAY_SIZE_2K_WIDTH 2016
#define FM_PLAY_SIZE_2K_HEIGHT 1344

#ifndef __ASSEMBLER__
#include <stdint.h>

#include "fm_event.h"

/* Stock's in-camera playback found no entry for a clip of width x height and
 * is about to refuse it. A subscriber that records that size sets *known, and
 * the clip is played as 3840x2160. A subscriber leaves other sizes alone. */
struct FM_StockPlaySizeAsked { uint32_t width, height; int *known; };
FM_EVENT(FM_StockPlaySizeAsked, FM_EVENT_TASK, "playback", 0, 0);
#endif
