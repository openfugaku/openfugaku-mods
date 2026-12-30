/* menu-order on the X-Processor Pro (X-T20 2.11, X100F 2.12) and the X-S10 3.11: the REC menu's
 * I.Q. page in the X100VI's IMAGE QUALITY order, as far as these bodies have the rows. Rows are
 * named by their stock tables, not their keys (the keys differ per body). lib/menu asks for the
 * order (xpp_menu_stock_order) wherever it restates the I.Q. list's stock rows and resources,
 * before it places the mod rows, so a mod row placed after a stock row moves with it and a list
 * rebuild keeps the order. A table the body does not name is skipped (the references are weak).
 * Every other stock row (MONOCHROMATIC COLOR, COLOR CHROME, LENS MODULATION OPTIMIZER) stays
 * after the listed row it follows. IMAGE SIZE stays the first row, which the boot table walk
 * reads before any mod code. The X70 mod's AE/AF & SCENE page has no counterpart here.
 */
#include "x70mod.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_entries.h"

#ifndef XPP_MENU_LAYOUT   /* with lib/menu's XPP_MENU_LAYOUT (x100f-212.h) layout.c orders every list instead */
#define WEAK __attribute__((weak))
extern char recmenu_pixel_table[] WEAK, recmenu_quality_table[] WEAK, recmenu_rawcomp_table[] WEAK;
extern char recmenu_fsim_table[] WEAK, custom_set_call_table[] WEAK, custom_set_save_table[] WEAK;
extern char custom_menu_table[] WEAK, recmenu_grain_table[] WEAK, recmenu_wb_table[] WEAK;
extern char recmenu_drange_table[] WEAK, recmenu_highlight_table[] WEAK, recmenu_shadow_table[] WEAK;
extern char recmenu_stillcolor_table[] WEAK, recmenu_sharpness_table[] WEAK, recmenu_nr_table[] WEAK;
extern char setup_r_noise_dec_table[] WEAK, recmenu_color_space_table[] WEAK, recmenu_pixelmapping_table[] WEAK;

static const char *const order_tables[] = {
    recmenu_pixel_table,        /* IMAGE SIZE (stays first) */
    recmenu_quality_table,      /* IMAGE QUALITY */
    recmenu_rawcomp_table,      /* RAW RECORDING */
    recmenu_fsim_table,         /* FILM SIMULATION */
    custom_set_call_table,      /* SELECT CUSTOM SETTING: under FILM SIMULATION, as RECIPES on the X100VI */
    custom_set_save_table,      /* EDIT/SAVE CUSTOM SETTING */
    custom_menu_table,          /* EDIT/SAVE CUSTOM SETTING as one page (X-S10: UI_SETP_CUSTOM_MENU) */
    recmenu_grain_table,        /* GRAIN EFFECT */
    recmenu_wb_table,           /* WHITE BALANCE */
    recmenu_drange_table,       /* DYNAMIC RANGE */
    recmenu_highlight_table,    /* HIGHLIGHT TONE */
    recmenu_shadow_table,       /* SHADOW TONE */
    recmenu_stillcolor_table,   /* COLOR */
    recmenu_sharpness_table,    /* SHARPNESS */
    recmenu_nr_table,           /* NOISE REDUCTION */
    setup_r_noise_dec_table,    /* LONG EXPOSURE NR */
    recmenu_color_space_table,  /* COLOR SPACE */
    recmenu_pixelmapping_table, /* PIXEL MAPPING */
};

enum { UNLISTED = 0xff, TOP = 0xff };
volatile int menu_order_applied;                        /* rows ordered (tests); -1 refused */

/* order[i] is the stock I.Q. row shown at position i. An unlisted stock row stays after the
 * listed row before it in stock order. A listed row the order moves up (above a listed row
 * that preceded it) takes no rows along: the rows after it stay with the listed row before it.
 * Unlisted rows before every listed row stay on top. */
int xpp_menu_stock_order(unsigned int list, const struct menu_row *stock, unsigned int count,
    unsigned char *order)
{
    unsigned char rank[UNLISTED], owner[UNLISTED], used[UNLISTED];
    unsigned int n = 0, i, k, j, anchor = TOP, highest = 0;
    if (list != XPP_MENU_SETUP_IMAGE) return 0;
    if (count >= UNLISTED) { menu_order_applied = -1; return 0; }
    for (k = 0; k < count; ++k) {
        used[k] = 0, rank[k] = UNLISTED;
        for (i = 0; i < sizeof order_tables / sizeof order_tables[0] && rank[k] == UNLISTED; ++i)
            if (order_tables[i] && stock[k].child == (unsigned int)order_tables[i]) rank[k] = (unsigned char)i;
    }
    for (k = 0; k < count; ++k)
        if (rank[k] == UNLISTED) owner[k] = (unsigned char)anchor;
        else if (anchor == TOP || rank[k] > highest) anchor = k, highest = rank[k];
    for (k = 0; k < count; ++k)
        if (rank[k] == UNLISTED && owner[k] == TOP) order[n++] = (unsigned char)k, used[k] = 1;
    for (i = 0; i < sizeof order_tables / sizeof order_tables[0]; ++i)
        for (k = 0; k < count; ++k)
            if (!used[k] && rank[k] == i) {
                order[n++] = (unsigned char)k, used[k] = 1;
                for (j = k + 1; j < count; ++j)
                    if (rank[j] == UNLISTED && owner[j] == k) order[n++] = (unsigned char)j, used[j] = 1;
                break;
            }
    for (k = 0; k < count; ++k)
        if (!used[k]) order[n++] = (unsigned char)k;
    menu_order_applied = (int)n;
    return 1;
}
#endif
