/* The X-E3, X-T20, X-T2 and X100F share these readers through target symbols.
 * The Q tile and I.Q. row value use ui_property_value, which ends in setp_get_live64
 * (setp_effective_get, then r1 = 0); setp_effective_get sees the wrapper's call
 * for every caller and never answers it an extra key (README.md, "Cursor and value").
 *
 * The entry hook below asks for the shown key with ui_property_value's own caller, as the
 * X-T3's xt3-511/value_readers.c does on uilib_property_value. The callers declared readers
 * (xpp_menu_stock_body_readers) use each body's verified native return-site symbols.
 *
 * ui_property_value runs many times per drawn frame, so the hook
 * returns at once for any caller that is not a declared reader: it does not reach
 * xpp_menu_stock_shown, and so it does not trace those callers. (Asking for every caller made
 * the graph board's UI slow enough to drop a 9M-instruction MENU/OK tap in the NOISE REDUCTION
 * popup.) To trace again, call xpp_menu_stock_shown for every caller. */
#include "x70mod.h"
#include "fm_hook.h"

extern int xpp_menu_stock_shown(unsigned int setting, unsigned int *key, unsigned int caller);
extern volatile unsigned char ui_mode;
extern char ui_list_value_return[], ui_item_film_value_return[], ui_item_value_return[];

enum { MODE_REC = 3, MODE_SETUP_REC = 5 };

/* These three item lookups consume r0 alone. The list and item value paths search until the
 * end row, so an extra key finds its added resource record. The Film Simulation lookup also
 * checks for filter submenus. The shooting screen's caller consumes both r0 and r1.
 * stock_rows.c reads this list after its shared readers. */
const unsigned int xpp_menu_stock_body_readers[] = {
    (unsigned int)ui_list_value_return, (unsigned int)ui_item_film_value_return,
    (unsigned int)ui_item_value_return, 0
};

/* ui_property_value(setting): answered with the extra key for a declared reader. Only r0 of
 * the answer is set (the thunk does not restore r1); every declared reader uses r0 alone. */
int ui_property_value_hook(unsigned int *args)
{
    unsigned int caller = args[-1], mode;
    if (caller != (unsigned int)ui_list_value_return && caller != (unsigned int)ui_item_film_value_return &&
        caller != (unsigned int)ui_item_value_return)
        return 0;
    mode = ui_mode;
    /* REC and SET-UP from REC only: playback (RAW CONVERSION) and SET-UP from playback keep
     * stock's answer. */
    if (mode != MODE_REC && mode != MODE_SETUP_REC) return 0;
    return xpp_menu_stock_shown(args[0], &args[0], caller);
}

FM_HOOK_ENTRY_ARGS(ui_property_value, ui_property_value_hook);
