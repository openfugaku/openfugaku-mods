/* Runtime menu context, independent of native node layout. A closed node may
 * retain its last table pointer; pointer ownership alone cannot expose a page. */
#ifndef XPP_MENU_CONTEXT_H
#define XPP_MENU_CONTEXT_H

enum { MODE_REC = 3, MODE_PLAY = 4, MODE_SETUP_REC = 5, MODE_SETUP_PLAY = 6 };

static inline int xpp_menu_mode_allowed(unsigned int mode)
{
    return mode == MODE_REC || mode == MODE_PLAY ||
        mode == MODE_SETUP_REC || mode == MODE_SETUP_PLAY;
}

static inline int xpp_menu_context_open(unsigned int mode, unsigned int active)
{
    /* Only the observed active value is accepted; unknown values fail closed. */
    return xpp_menu_mode_allowed(mode) && active == 1;
}

static inline int xpp_menu_context_has_page(unsigned int mode, unsigned int active,
                                          int preparing, int owned_page)
{
    return xpp_menu_context_open(mode, active) && (preparing || owned_page);
}

#endif
