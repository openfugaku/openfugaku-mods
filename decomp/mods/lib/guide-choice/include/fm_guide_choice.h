#ifndef FM_GUIDE_CHOICE_H
#define FM_GUIDE_CHOICE_H

/* FM_GUIDE_CHOICE_ROWS: 1 where the added guides are also rows of stock's own list.
 * FM_GUIDE_CHOICE_READ: 1 where the guide stock is set to can be read.
 * FM_GUIDE_CHOICE_COMMIT: 1 where it can be chosen.
 * FM_GUIDE_CHOICE_SWITCH: 1 where the display's own switch for the guide can be set. */
#include "fm_stock_framing_guide.h"
#include "fm_stock_framing_guide_rows.h"
#include <target/fm_guide_choice_facts.h>

#define FM_GUIDE_CHOICE_READ FM_STOCK_FRAMING_GUIDE_READ
#define FM_GUIDE_CHOICE_COMMIT (FM_GUIDE_CHOICE_ROWS || FM_STOCK_FRAMING_GUIDE_COMMIT)
#define FM_GUIDE_CHOICE_SWITCH FM_STOCK_FRAMING_GUIDE_SWITCH

#if FM_GUIDE_CHOICE_READ
/* From any task. */
enum FM_FramingGuide FM_GuideChoice_saved(void);
#endif
#if FM_GUIDE_CHOICE_COMMIT
/* UI task; false when stock refuses it now. */
bool FM_GuideChoice_commit(enum FM_FramingGuide guide);
#endif
#if FM_GUIDE_CHOICE_SWITCH
/* Put a saved guide back, from the task that reads the settings. */
void FM_GuideChoice_restore(enum FM_FramingGuide guide);
bool FM_GuideChoice_shown(void);
void FM_GuideChoice_show(bool shown);
#endif
#if FM_GUIDE_CHOICE_ROWS
bool FM_GuideChoice_addRows(const struct FM_StockFramingGuideRowsOwner *owner);
void FM_GuideChoice_changed(void);
#endif

#endif
