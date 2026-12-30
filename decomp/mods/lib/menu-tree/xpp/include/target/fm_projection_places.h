#ifndef FM_PROJECTION_PLACES_H
#define FM_PROJECTION_PLACES_H

/* The stock lists a declared row can join on this body, by the place a mod
 * names. A list the body's menu engine does not extend has no macro, and a
 * tree attached there gets no row. FM_PROJECTION_HAS_<library> comes from the
 * build: BUTTON/DIAL SETTING and the movie menu are bound by their own
 * libraries. */
#include "x70_menu.h"

#define FM_PROJECTION_LIST_shooting XPP_MENU_SETUP_IMAGE
#define FM_PROJECTION_LIST_setup XPP_MENU_SETUP_ROOT
#define FM_PROJECTION_LIST_save_data XPP_MENU_SETUP_SAVE_DATA
#if defined(FM_XT20_STOCK_MENU) || defined(XPP_SCREEN_ROWS) || \
    (defined(XPP_MENU_LAYOUT) && defined(XPP_SETUP_SCREEN_STOCK_ROWS))
#define FM_PROJECTION_LIST_screen_setup XPP_MENU_SETUP_SCREEN
#endif
#if defined(FM_XT20_STOCK_MENU) || defined(XPP_MENU_AFMF)
#define FM_PROJECTION_LIST_af_mf XPP_MENU_SETUP_AFMF
#endif
#if defined(FM_XT20_STOCK_MENU) || defined(XPP_MENU_SHOOTING)
#define FM_PROJECTION_LIST_shooting_setting XPP_MENU_SETUP_SHOOTING
#endif
#ifdef FM_XT20_STOCK_MENU
#define FM_PROJECTION_LIST_raw_conversion XPP_MENU_SETUP_RAW_CONVERSION
#endif
#ifdef FM_PROJECTION_HAS_menu_buttons
#define FM_PROJECTION_LIST_button_dial XPP_MENU_SETUP_BUTTONS
#endif
#ifdef FM_PROJECTION_HAS_menu_movie
#define FM_PROJECTION_LIST_movie XPP_MENU_SETUP_MOVIE
#endif

#endif
