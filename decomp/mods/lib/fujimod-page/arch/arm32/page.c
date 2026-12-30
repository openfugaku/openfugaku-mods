/* FUJIMOD: one page of mod tools, a row of the SHOOTING MENU. Each tool keeps its own declaration,
 * behavior and settings; only its row's parent is this page. icons.py draws
 * this row's icon and the page rows' icons; each mod names its row's in its
 * own assets.json. Rows still written by hand point at &fujimod_page_item:
 * the build writes that record for this page. */
#include "fm_menu_declare.h"

#ifdef FM_XT20_STOCK_MENU
/* The X-T20 menu engine nests pages, so the tools have a page of their own
 * inside FUJIMOD SET-UP. */
FM_MENU(fujimod_set_up, PAGE("FUJIMOD SET-UP"));
FM_MENU_ATTACH(fujimod_set_up, IN(setup), ORDER(416));
FM_MENU(fujimod_page, PAGE("DEV TOOLS"));
FM_MENU_ATTACH(fujimod_page, IN(fujimod_set_up), ORDER(416));
#else
FM_MENU(fujimod_page, PAGE("FUJIMOD"));
FM_MENU_ATTACH(fujimod_page, IN(shooting));
#endif
