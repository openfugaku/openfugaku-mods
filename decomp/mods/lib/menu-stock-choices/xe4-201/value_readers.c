/* X-E4 2.01: the X-T4's value readers (xt4-212/value_readers.c) on the X-E4's UILIB overlay. The
 * stock code that draws a setting's Q tile and its I.Q. menu row value reads the setting through
 * uilib_property_value, which ends in setp_get_live64; the entry hook below answers the shown extra
 * key to the three declared readers. They are every call of it in the overlay whose value then
 * looks an item record up: uilib_item_record_value_return, and two calls in the routine that holds
 * the X-T4's one uilib_item_record_word_return, the item's own setting (word_return) and that of an
 * item found by its list index (word2_return, the one the X-Pro3 declares).
 *
 * FILM SIMULATION is property 0x42d here. uilib_property_value reads it as 0x430
 * (UI_SETP_FILM_SIM_MOVIE) instead while property 0x372 is 0x20 and uilib_film_sim_direct() is not
 * 1, as the X-T3 does with its own numbers: the hook asks for 0x430's row then.
 * test_value_readers.py beside this file checks these stock words. */
#include "x70mod.h"
#include "fm_hook.h"

extern int xpp_menu_stock_shown(unsigned int setting, unsigned int *key, unsigned int caller);
extern unsigned long long setp_get_live64(unsigned int setting);
extern char uilib_film_sim_direct[];
extern char uilib_item_record_value_return[], uilib_item_record_word_return[], uilib_item_record_word2_return[];
extern volatile unsigned char ui_mode;

enum { MODE_REC = 3, MODE_SETUP_PLAY = 6, FILM_SIM = 0x42d, FILM_SIM_MOVIE = 0x430,
       SOURCE_PROPERTY = 0x372, SOURCE_OTHER = 0x20 };

/* lib/menu-stock-choices' stock_rows.c reads it after its shared readers. */
const unsigned int xpp_menu_stock_body_readers[] = {
    (unsigned int)uilib_item_record_value_return, (unsigned int)uilib_item_record_word_return,
    (unsigned int)uilib_item_record_word2_return, 0
};

/* The overlay arena is out of a branch's reach of the exec region: call through a register. */
static int film_sim_direct(void)
{
    int (*fn)(void);
    __asm__("" : "=r"(fn) : "0"(uilib_film_sim_direct));
    return fn();
}

/* uilib_property_value(property): answered with the extra key for a declared reader. Only r0
 * of the answer is set; the readers use r0 alone. */
int uilib_property_value_hook(unsigned int *args)
{
    unsigned int mode = ui_mode;
    unsigned int setting = args[0];
    if (mode < MODE_REC || mode > MODE_SETUP_PLAY) return 0;
    if (setting == FILM_SIM && film_sim_direct() != 1 && setp_get_live64(SOURCE_PROPERTY) == SOURCE_OTHER)
        setting = FILM_SIM_MOVIE;
    return xpp_menu_stock_shown(setting, &args[0], args[-1]);
}

FM_ARM32_LONG_ENTRY_ARGS(uilib_property_value, uilib_property_value_hook);
