/* X-T3 5.11: the stock code that draws a setting's Q tile and its I.Q. menu row value reads
 * the setting through uilib_property_value (0x33e6870, a UILIB overlay function with over a
 * thousand direct callers), which ends in setp_get_live64 (0x1b60cd0); setp_effective_get sees
 * that wrapper's own call for every caller and never answers it an extra key (README.md,
 * "Cursor and value").
 *
 * The entry hook below asks for the shown key with uilib_property_value's own caller. The
 * callers declared readers (xpp_menu_stock_body_readers) are two item value lookups: each
 * reads an item's current value through uilib_property_value and returns a word of the record
 * of the row with that key in the item's table (stock 0x1b5df74, rows up to the end row,
 * record 0 when the key is absent). With the extra key they find the extra row of a bound
 * list: the Q list's tile word for the Q tile.
 *
 * Property 0x2fc (FILM SIMULATION) is read as 0x2ff (UI_SETP_FILM_SIM_MOVIE) instead while
 * property 0x264 is 0x20 and uilib_film_sim_direct() is not 1 (0x33e6908..0x33e6928): ask for
 * 0x2ff's extra key when movie-film is enrolled, otherwise keep stock's answer. */
#include "x70mod.h"
#include "fm_hook.h"

extern int xpp_menu_stock_shown(unsigned int setting, unsigned int *key, unsigned int caller);
extern unsigned long long setp_get_live64(unsigned int setting);
extern char uilib_film_sim_direct[], uilib_item_record_value_return[], uilib_item_record_word_return[];
extern volatile unsigned char ui_mode;

enum { MODE_REC = 3, MODE_SETUP_PLAY = 6, FILM_SIM = 0x2fc, FILM_SIM_MOVIE = 0x2ff,
       SOURCE_PROPERTY = 0x264, SOURCE_OTHER = 0x20 };

/* lib/menu-stock-choices' stock_rows.c reads it after its shared readers. */
const unsigned int xpp_menu_stock_body_readers[] = {
    (unsigned int)uilib_item_record_value_return, (unsigned int)uilib_item_record_word_return, 0
};

/* The overlay arena is out of a branch's reach of the exec region: call through a register. */
static int film_sim_direct(void)
{
    int (*fn)(void);
    __asm__("" : "=r"(fn) : "0"(uilib_film_sim_direct));
    return fn();
}

/* uilib_property_value(property): answered with the extra key for a declared reader. Only r0
 * of the answer is set; both readers use r0 alone. */
int uilib_property_value_hook(unsigned int *args)
{
    unsigned int mode = ui_mode;
    unsigned int setting = args[0];
    if (mode < MODE_REC || mode > MODE_SETUP_PLAY) return 0;
    if (setting == FILM_SIM && !film_sim_direct() && setp_get_live64(SOURCE_PROPERTY) == SOURCE_OTHER)
        setting = FILM_SIM_MOVIE;
    return xpp_menu_stock_shown(setting, &args[0], args[-1]);
}

FM_ARM32_LONG_ENTRY_ARGS(uilib_property_value, uilib_property_value_hook);
