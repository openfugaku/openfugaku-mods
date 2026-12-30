#ifndef FM_STOCK_FRAMING_GUIDE_H
#define FM_STOCK_FRAMING_GUIDE_H

#include <stdbool.h>
#include "fm_stock_settings.h"
/* FM_STOCK_FRAMING_GUIDE_READ: 1 where the guide stock is set to can be read.
 * FM_STOCK_FRAMING_GUIDE_COMMIT: 1 where it can be chosen.
 * FM_STOCK_FRAMING_GUIDE_SWITCH: 1 where the display's own switch for the guide can be set. */
#include <target/fm_stock_framing_guide_facts.h>

#if FM_STOCK_FRAMING_GUIDE_READ
/* The guide stock is set to, from any task. */
enum FM_FramingGuide FM_StockFramingGuide_saved(void);
#endif

#if FM_STOCK_FRAMING_GUIDE_COMMIT
/* UI task: choose one of stock's guides; false when stock refuses it now. */
static inline bool FM_StockFramingGuide_commit(enum FM_FramingGuide guide)
{
    return FM_StockSettingsCommitGuide(FM_StockSettingsBody(), guide);
}
#endif

#if FM_STOCK_FRAMING_GUIDE_SWITCH
/* Put a saved guide back, from the task that reads the settings. */
void FM_StockFramingGuide_restore(enum FM_FramingGuide guide);
/* The rear screen's own switch for the guide (DISP. CUSTOM SETTING > FRAMING GUIDELINE). */
bool FM_StockFramingGuide_shown(void);
void FM_StockFramingGuide_show(bool shown);
#endif

#endif
