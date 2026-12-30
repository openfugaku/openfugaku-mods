#ifndef FM_STILL_COLOR_MEMORY_H
#define FM_STILL_COLOR_MEMORY_H

/* The tables are lent for the run on the bodies whose arena is taken per run,
 * and kept on the heap between shots on the ones that hold it.
 *
 * A feature is compiled with the target's card_compile_defines and without
 * its header, so the target says there what else it has:
 *   XPP_STILL_FILM_LOOKS        its settings bank says which film the next
 *                               still takes (queries.c)
 *   XPP_STILL_CONVERSION_LOOKS  RAW CONVERSION runs the passes, with levels
 *                               of its own (raw-conversion/color.c)
 *   XPP_LIVE_VIEW_LOOKS         live view shows looks (lib/live-view-looks)
 * X-Processor 4 has COLOR CHROME EFFECT of its own. */
#include "x70_color_chrome.h"

void FM_StillColorLend(void *tables);
void FM_StillColorRecordTags(void);

#define FM_STILL_HAS_COLOR 1
#define FM_STILL_COLOR_PREVIEWS 1
#define FM_STILL_COLOR_MEMORY .table_bytes = sizeof(struct x70_chrome_tables), .lend_tables = FM_StillColorLend
#ifdef XP4_TARGET
#define FM_STILL_COLOR_STOCK_EFFECT 1
#else
#define FM_STILL_COLOR_STOCK_EFFECT 0
#endif
#ifdef XPP_STILL_FILM_LOOKS
#define FM_STILL_COLOR_FILM_LOOKS 1
#else
#define FM_STILL_COLOR_FILM_LOOKS 0
#endif
#ifdef XPP_LIVE_VIEW_LOOKS
#define FM_STILL_COLOR_LIVE_VIEW 1
#else
#define FM_STILL_COLOR_LIVE_VIEW 0
#endif
#ifdef XPP_STILL_CONVERSION_LOOKS
#define FM_STILL_COLOR_CONVERTS 1
#define FM_STILL_COLOR_ALSO(name) FM_ON(FM_BootSettings, FM_StillColorRecordTags)
#else
#define FM_STILL_COLOR_CONVERTS 0
#define FM_STILL_COLOR_ALSO(name) _Static_assert(1, #name)
#endif

#endif
