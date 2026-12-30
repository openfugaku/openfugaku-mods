#ifndef FM_STILL_JPEG_H
#define FM_STILL_JPEG_H

#include <stdbool.h>
#include <stdint.h>
#include "fm_event.h"

/* Select the first attempt scale for a FINE still JPEG. Borrowed until the subscriber returns. */
struct FM_StillJpegFine { bool *ultrafine; };
FM_EVENT(FM_StillJpegFine, FM_EVENT_TASK, "still processing", 0, 0);

/* X-Processor 4: before each quantization table build, outside the still too. args are stock's
 * channel, scale, option and alternate flag; a subscriber may change the scale. */
struct FM_StillJpegTables { unsigned int *args; };
FM_EVENT(FM_StillJpegTables, FM_EVENT_TASK, "JPEG table submit", 0, 0);

/* Only the primary encoder call owning this lease can substitute the
 * original profile size for its smaller input. End every acquired lease. */
bool FM_StillJpeg_beginWindow(unsigned int width, unsigned int height,
                              unsigned int saved_width, unsigned int saved_height);
void FM_StillJpeg_endWindow(void);
#endif
