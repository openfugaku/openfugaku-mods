/* Stock's ALL-I H.265 codecs and higher movie bit rates. Linking the service
 * offers the ALL-I codec rows and the 720 / 360 Mbps bit rates in the camera's
 * movie menus. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "fm_event.h"

/* The camera is drawing the Q menu tile of an added bit rate, mbps megabits a
 * second. A subscriber sets *art to the tile's picture, in the format stock
 * draws (GVFF on X-Processor 5), 80 by 48, in storage that stays valid. */
struct FM_MovieAllIntraTile { uint32_t mbps; const void **art; };
FM_EVENT(FM_MovieAllIntraTile, FM_EVENT_TASK, "screen drawing", 0, 0);

/* The recording screen is drawing an H.265 codec mark. all_intra: the codec
 * being recorded is an ALL-I one. A subscriber sets *mark to show stock's
 * ALL-Intra mark; *mark starts false, which keeps stock. */
struct FM_MovieAllIntraMark { bool all_intra; bool *mark; };
FM_EVENT(FM_MovieAllIntraMark, FM_EVENT_TASK, "screen drawing", 0, 0);
