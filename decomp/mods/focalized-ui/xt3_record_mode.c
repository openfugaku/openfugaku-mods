/* X-T3 5.11 menu-tree record-mode sync: stock row availability depends on
 * input_record_mode (still vs movie), so mode changes emit FM_MenuChanged.
 * Listed only in mod.json xp4_targets.xt3-511.sources; xp4.sources uses
 * xt3_record_mode_none.c. */
#include "xt3_record_mode.h"
#include "fm_menu_events.h"

extern volatile unsigned char input_record_mode;
static unsigned char xt3_record_mode_known, xt3_record_mode;

int Focalized_xt3RecordModeSync(void)
{
    unsigned char mode = input_record_mode;
    int changed;
    if (xt3_record_mode_known && xt3_record_mode == mode) return 0;
    changed = xt3_record_mode_known != 0;
    xt3_record_mode = mode;
    xt3_record_mode_known = 1;
    if (changed) FM_MenuChanged_emit();
    return changed;
}

int Focalized_xt3RecordModePending(void)
{
    return xt3_record_mode_known && input_record_mode != xt3_record_mode;
}
