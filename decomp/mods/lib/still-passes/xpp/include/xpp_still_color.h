#ifndef XPP_STILL_COLOR_H
#define XPP_STILL_COLOR_H

#include "target/fm_still_link.h"
#include "target/fm_still_color_memory.h"
#include "../../include/fm_still_color.h"

struct x70_chrome_tables;

/* The tables for a look, held until unpinned, or NULL when they are not
 * ready. Unpin after either answer. */
const struct x70_chrome_tables *FM_XppColorPin(const FM_StillColorLook *);
void FM_XppColorUnpin(void);

/* The user's look, where the tables are lent for a run. */
extern FM_StillColorLook FM_XppColorChosen;

#endif
