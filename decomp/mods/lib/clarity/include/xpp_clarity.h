#ifndef FM_XPP_CLARITY_H
#define FM_XPP_CLARITY_H

/* One workspace layout for the XPP row kernel and all of its callers. The
 * largest supported raster is 6240 x 4160, with up to 195 x 130 cells. */
#undef X70_CLARITY_MAX_COLUMNS
#undef X70_CLARITY_MAX_ROWS
#undef X70_CLARITY_MAX_WIDTH
#undef X70_CLARITY_MAX_HEIGHT
#define X70_CLARITY_MAX_COLUMNS 195u
#define X70_CLARITY_MAX_ROWS 130u
#define X70_CLARITY_MAX_WIDTH 6240u
#define X70_CLARITY_MAX_HEIGHT 4160u

#include "x70_clarity.h"

int xpp_clarity_analyze_begin(const unsigned char *data, unsigned int width, unsigned int height,
                              unsigned int stride, struct x70_clarity_shot *shot);
void xpp_clarity_analyze_rows(const unsigned char *data, unsigned int stride, unsigned int first,
                              unsigned int end, struct x70_clarity_shot *shot,
                              struct x70_clarity_scratch *scratch);

#endif
