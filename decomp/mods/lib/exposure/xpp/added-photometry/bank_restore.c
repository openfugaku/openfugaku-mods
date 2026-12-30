/* Native C1-C7 restore applies each saved property through
 * custom_setting_snapshot(op=0x5b, prop). Retire Highlight before its stock
 * PHOTOMETRY value is restored; the stock function then runs unchanged. */
#include "fm_hook.h"
#include "../../include/target/fm_added_photometry_xpp.h"

int highlight_custom_setting_snapshot(unsigned int *args)
{
    highlight_xpp_custom_setting_restored(args[0], args[1]);
    return 0;
}

FM_HOOK_ENTRY_ARGS(custom_setting_snapshot, highlight_custom_setting_snapshot);
