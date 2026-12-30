/* X-Processor Pro REC movie-tab binding (RECMENU_MOVIE_TBL). */
#include "x70_menu.h"
#include "xpp_menu_lists.h"
#include "x70mod.h"

struct xpp_menu_list ui_movie_menu_node = { XPP_MENU_SETUP_MOVIE };

extern char recmenu_movie_table[];
extern const struct menu_row recmenu_movie_rows[];
extern const struct menu_resource recmenu_movie_resources[];
/* The body's stock rows: generated XPP_STOCK_MOVIE_ROW_LIST when the target exports
 * recmenu_movie_rows, the target header's XPP_MOVIE_MENU_ROWS (X-T2 4.41), or the X-T20 2.11 fallback. */
#if defined(XPP_MOVIE_MENU_ROWS)
#define XPP_MOVIE_ROW_EXTERN(key, table) extern char table[];
#define XPP_MOVIE_ROW(key, table) {key, (unsigned int)table},
XPP_MOVIE_MENU_ROWS(XPP_MOVIE_ROW_EXTERN)
enum { STOCK_ROWS = XPP_MOVIE_MENU_STOCK_ROWS };
#elif defined(XPP_STOCK_MOVIE_ROW_LIST)
enum { STOCK_ROWS = XPP_STOCK_MOVIE_ROWS };
#else
#define XPP_MOVIE_MENU_ROWS(X) \
    X(0x05, recmenu_moviepixelsize_table) X(0x29, recmenu_movieafmode_table) X(0x08, recmenu_hdmi_table) \
    X(0x09, recmenu_4kout_table) X(0x8a, recmenu_rec_trigger_table) X(0x89, recmenu_mic_level_table) \
    X(0x3b, recmenu_mic_remote_table)
#define XPP_MOVIE_ROW_EXTERN(key, table) extern char table[];
#define XPP_MOVIE_ROW(key, table) {key, (unsigned int)table},
XPP_MOVIE_MENU_ROWS(XPP_MOVIE_ROW_EXTERN)
enum { STOCK_ROWS = 7 };
#endif

#ifndef XPP_MOVIE_MENU_EXTRA
#define XPP_MOVIE_MENU_EXTRA XPP_MENU_ENTRIES
#endif
struct menu_row xpp_menu_movie_rows[STOCK_ROWS + XPP_MOVIE_MENU_EXTRA + 1] = {
#if defined(XPP_MOVIE_MENU_ROWS)
    XPP_MOVIE_MENU_ROWS(XPP_MOVIE_ROW)
#else
    XPP_STOCK_MOVIE_ROW_LIST,
#endif
    {XPP_MENU_ROW_END, 0},
};
struct menu_resource xpp_menu_movie_resources[STOCK_ROWS + XPP_MOVIE_MENU_EXTRA];
const struct xpp_menu_stock_list xpp_menu_movie_list = {
    recmenu_movie_table, recmenu_movie_resources, STOCK_ROWS, 1, XPP_MOVIE_LIST_HEAD,
    xpp_menu_movie_rows, xpp_menu_movie_resources, recmenu_movie_rows,
};
FM_HOOK_WORD((unsigned int)recmenu_movie_table + XPP_MENU_ROWS_OFFSET, xpp_menu_movie_rows, recmenu_movie_rows,
              FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_movie_table + XPP_MENU_RESOURCES_OFFSET, xpp_menu_movie_resources,
              recmenu_movie_resources, FM_PHASE_STARTUP);
