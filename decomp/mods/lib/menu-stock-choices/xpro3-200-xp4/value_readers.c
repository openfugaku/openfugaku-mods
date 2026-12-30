/* X-Pro3 2.00: the port of xe4-201/value_readers.c (lib/films/picker/xpro3-200-xp4 README.md; #2094, lane p3films). The stock code that
 * draws the FILM SIMULATION Q tile and I.Q. row value reads the setting through uilib_property_value (0x358074c, UILIB
 * overlay; the X-E4 0x3a88c3c), which ends in setp_get_live64 (0x1cf5c4c), so it never sees an added film's key. The
 * entry hook answers the shown key to the declared readers, the item value lookups that read an item's value through
 * uilib_property_value and then return a word of the record of the row with that key: call returns 0x35a441c (the X-E4
 * 0x3aadf44) and 0x35a99b0 (0x3ab3670). The X-E4's third reader (0x3ab35d4) has no X-Pro3 twin: its twin function
 * 0x35a98c4 has only the second lookup (xpro3re).
 *
 * The movie-film read, as on the X-E4: uilib_property_value reads 0x436 as 0x43c instead while property 0x330 is 0x20
 * and uilib_film_sim_direct() (veneer 0x39325e0) is not 1 (0x358090c..0x3580938; X-E4 0x49a / 0x4a0 / 0x372); then
 * the FILM SIMULATION read keeps stock's answer. */
#include "x70mod.h"
#include "fm_hook.h"

extern int xpp_menu_stock_shown(unsigned int setting, unsigned int *key, unsigned int caller);
extern unsigned long long setp_get_live64(unsigned int setting);
extern char uilib_film_sim_direct[], uilib_item_record_value_return[], uilib_item_record_word2_return[];
extern volatile unsigned char ui_mode;

enum { MODE_REC = 3, MODE_SETUP_PLAY = 6, FILM_SIM = 0x3d4, SOURCE_PROPERTY = 0x330, SOURCE_OTHER = 0x20 };

/* lib/menu-stock-choices' stock_rows.c reads it after its shared readers. */
const unsigned int xpp_menu_stock_body_readers[] = {
    (unsigned int)uilib_item_record_value_return, (unsigned int)uilib_item_record_word2_return, 0
};

/* The overlay arena is out of a branch's reach of the exec region: call through a register. */
static int film_sim_direct(void)
{
    int (*fn)(void);
    __asm__("" : "=r"(fn) : "0"(uilib_film_sim_direct));
    return fn();
}

/* uilib_property_value(property): answered with the extra key for a declared reader. Only r0 of the answer is set; the
 * readers use r0 alone. */
int uilib_property_value_hook(unsigned int *args)
{
    unsigned int mode = ui_mode;
    if (mode < MODE_REC || mode > MODE_SETUP_PLAY) return 0;
    if (args[0] == FILM_SIM && !film_sim_direct() && setp_get_live64(SOURCE_PROPERTY) == SOURCE_OTHER) return 0;
    return xpp_menu_stock_shown(args[0], &args[0], args[-1]);
}

#ifdef XPP_MENU_UI_LIVE_GATE
/* lib/menu xpp_ui_live: 0 in idle REC (stock's menu closed, no UI event or close animation): straight to stock. */
XPP_LONG_GATED_ENTRY_HOOK(uilib_property_value, uilib_property_value_hook, xpp_ui_live);
#else
FM_ARM32_LONG_ENTRY_ARGS(uilib_property_value, uilib_property_value_hook);
#endif
