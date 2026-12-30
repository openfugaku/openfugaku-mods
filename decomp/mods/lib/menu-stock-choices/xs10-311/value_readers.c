/* X-S10 3.11: the X-T4's value readers (xt4-212/value_readers.c) on the X-S10's UILIB overlay
 * (stream-00b40274). The stock code that draws a setting's Q tile and its I.Q. menu row value
 * reads the setting through uilib_property_value, which ends in setp_get_live64; the entry hook
 * below answers the shown extra key to the declared readers: the item record value lookup, whose
 * X-S10 routine reads the property at two return sites (uilib_item_record_value_return, the
 * X-T4's site, and uilib_item_record_value_return_first, a path the X-T4 routine lacks), and
 * uilib_item_record_word_return. All four are located rows of the X-S10's mod-symbol fact.
 *
 * FILM SIMULATION is property 0x446 and REC MODE 0x384 here (menu_setting_names; the X-T4's 0x42e
 * and 0x371). As on the X-T4, the hook keeps stock's answer whenever REC MODE is 0x20, a read stock
 * may redirect to FILM SIMULATION MOVIE (0x449). test_value_readers.py beside this file checks the
 * stock words. */
#include "x70mod.h"
#include "fm_hook.h"

extern int xpp_menu_stock_shown(unsigned int setting, unsigned int *key, unsigned int caller);
extern unsigned long long setp_get_live64(unsigned int setting);
extern char uilib_item_record_value_return[], uilib_item_record_value_return_first[],
    uilib_item_record_word_return[];
extern volatile unsigned char ui_mode;

enum { MODE_REC = 3, MODE_SETUP_PLAY = 6, FILM_SIM = 0x446, SOURCE_PROPERTY = 0x384, SOURCE_OTHER = 0x20 };

/* lib/menu-stock-choices' stock_rows.c reads it after its shared readers. */
const unsigned int xpp_menu_stock_body_readers[] = {
    (unsigned int)uilib_item_record_value_return, (unsigned int)uilib_item_record_value_return_first,
    (unsigned int)uilib_item_record_word_return, 0
};

/* uilib_property_value(property): answered with the extra key for a declared reader. Only r0
 * of the answer is set; the readers use r0 alone. */
int uilib_property_value_hook(unsigned int *args)
{
    unsigned int mode = ui_mode;
    if (mode < MODE_REC || mode > MODE_SETUP_PLAY) return 0;
    if (args[0] == FILM_SIM && setp_get_live64(SOURCE_PROPERTY) == SOURCE_OTHER) return 0;
    return xpp_menu_stock_shown(args[0], &args[0], args[-1]);
}

FM_ARM32_LONG_ENTRY_ARGS(uilib_property_value, uilib_property_value_hook);
