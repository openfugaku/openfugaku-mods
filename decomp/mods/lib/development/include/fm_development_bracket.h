#ifndef FM_DEVELOPMENT_BRACKET_H
#define FM_DEVELOPMENT_BRACKET_H

#include <stdint.h>
#include "fm_development.h"
#include "fm_event.h"

/* What a camera asks while it develops a bracket with whole custom settings
 * (FM_Development_setBracketSettings). Provisional: X-Processor Pro asks. */

/* A frame is about to develop, or its white balance to be set. `settings`
 * holds what was set last; answer where that depends on the camera's drive
 * position now. */
struct FM_BracketSettingsAsked { struct FM_BracketSettings *settings; };
FM_EVENT(FM_BracketSettingsAsked, FM_EVENT_TASK, "still development", 0, 0);

/* Stock keeps a WB SHIFT per white balance mode, not per custom setting. */
struct FM_BracketShift {
    uint8_t mode_plus_one;          /* stock's white balance mode, and one; 0 for none */
    int8_t red, blue;
};
/* The shift saved with custom setting `custom` (0..N-1). Left alone, the
 * frame takes stock's shift for the setting's mode. */
struct FM_BracketShiftAsked { unsigned int custom; struct FM_BracketShift *shift; };
FM_EVENT(FM_BracketShiftAsked, FM_EVENT_TASK, "still development", 0, 0);
/* The mode custom setting `custom` holds with stock's shift for that mode
 * now; mode_plus_one 0 when either is unknown. */
struct FM_BracketShift FM_Development_bracketShiftNow(unsigned int custom);

#endif
