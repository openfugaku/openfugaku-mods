#ifndef FM_XPP_FOCAL_TAB_WALK_H
#define FM_XPP_FOCAL_TAB_WALK_H

/* Whether stock must change its mode for a page: SET UP has its own. */
static inline int FM_XppFocal_modeCrosses(int to_setup, unsigned int mode)
{
    return to_setup ? mode == XPP_UI_MODE_REC : mode == XPP_UI_MODE_SETUP_REC;
}

/* On a body without the direct switch (mode_switch.h), walking stock's tab list
 * from the shooting mode to SET UP takes the
 * keys pressed meanwhile: only for a row that opens one of stock's own screens,
 * not to follow the page's tab. The way back is always open, since live pickers
 * need the shooting mode. */
static inline int FM_XppFocal_walkRefused(int opens_stock_row, int to_setup, unsigned int mode)
{
#ifdef XPP_FOCAL_DIRECT_MODE_SWITCH
    (void)opens_stock_row; (void)to_setup; (void)mode;
    return 0;
#else
    return !opens_stock_row && to_setup && mode == XPP_UI_MODE_REC;
#endif
}

#endif
