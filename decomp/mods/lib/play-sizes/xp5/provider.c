/* X-Processor 5 playback size gate (NOTES.md). */
#include <stdint.h>

#include "fm_event.h"
#include "../include/fm_play_sizes.h"

FM_EVENT_DEFINE(FM_StockPlaySizeAsked);

#define PLAY_CODE_4K 9 /* xm5_play_size_table code of 3840x2160 */

int32_t FM_StockPlaySizeXp5_missing(uint32_t width, uint32_t height);
int32_t FM_StockPlaySizeXp5_missing(uint32_t width, uint32_t height)
{
    int known = 0;
    FM_StockPlaySizeAsked_emit(&(struct FM_StockPlaySizeAsked){width, height, &known});
    return known ? PLAY_CODE_4K : -1;
}
