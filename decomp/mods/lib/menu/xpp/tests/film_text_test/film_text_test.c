/* Test mod for lib/menu's X-T20 engine: a three-line XPP_MENU_TEXT in the stock FILM
 * SIMULATION picker's description box.
 *
 * The library's osd_line_object_draw hook already turns a message object that
 * names an XPP_MENU_TEXT into text; this mod only points one stock row's
 * description word (word 3 of the row's 12-word resource record, a message ID
 * in stock data) at the declaration. The row is RECMENU_FSIM_TBL's fifth
 * (value 12, PRO Neg. Std), whose stock description is three lines at the
 * box's own pitch, so the same row gives both the control and the mod text. */
#include "x70mod.h"
#include "xpp_menu_entries.h"

extern const char recmenu_fsim_resources[];

XPP_MENU_TEXT(film_text_test_lines, "AAAAAAAA\nBBBBBBBB\nCCCCCCCC");

/* Word 3 of row 5's record; the stock word is that row's description message. */
FM_HOOK_WORD((unsigned int)recmenu_fsim_resources + 48 * 5 + 12, XPP_MENU_TEXT_WORD(film_text_test_lines), 0x16f, FM_PHASE_STARTUP);
