/* Only the three stock row lookups in the UILIB overlay consume added keys.
 * Other property readers, including the movie film redirect, stay native. */
#include "x70mod.h"
#include "fm_hook.h"

extern int xpp_menu_stock_shown(unsigned int setting, unsigned int *key, unsigned int caller);
extern unsigned long long setp_get_live64(unsigned int setting);
extern char uilib_item_record_value_return[], uilib_item_record_word_return[], uilib_item_record_child_return[];
extern volatile unsigned char ui_mode;

const unsigned int xpp_menu_stock_body_readers[] = {
    (unsigned int)uilib_item_record_value_return, (unsigned int)uilib_item_record_word_return,
    (unsigned int)uilib_item_record_child_return, 0
};

int uilib_property_value_hook(unsigned int *args)
{
    unsigned int mode = ui_mode;
    if (mode < 3 || mode > 6) return 0;
    /* 0x3b581f0 can substitute 0x40c when the source property is 0x20. */
    if (args[0] == 0x409 && setp_get_live64(0x34e) == 0x20) return 0;
    return xpp_menu_stock_shown(args[0], &args[0], args[-1]);
}
FM_ARM32_LONG_ENTRY_ARGS(uilib_property_value, uilib_property_value_hook);
