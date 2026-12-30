/* The X-T3 5.11 stock menu as Focal rows: its tabs (I.Q., AF/MF, SHOOTING, FLASH, MOVIE,
 * SET UP, MY MENU, PLAYBACK), each tab's title and rows, and each row's current value as
 * stock captions it. The table reading is focal/xpp-menu-model's; this file holds the X-T3's
 * table keys and how a resource word becomes text.
 *
 * Stock keeps the menu as tables (menu_table_by_key, by the key of the key list at 0x135f3f8).
 * The tab tables are the consecutive keys 0x49 (RECMENU_IMAGE_TBL) to 0x50 (PLAYMENU_TBL); the
 * tabs shown over REC are chosen by xt3_read_shown_tabs. A table's
 * rows are {key, child} pairs ending at the row-end key; a 0x30-byte resource record per row
 * holds the tab title in word 0, the row caption in word 1 and, for a value row, the value
 * caption in word 2. A resource word is a UILIB message id, answered as UTF-16LE by
 * uilib_text_resolve(id, line).
 *
 * Values are applied by the pages that edit them (Focalized_xppMenuApplyChoice). */
#include <stdint.h>
#include "focal_xpp_menu_model.h"
#include "focal_stock_text.h"
#include "focal_xt3_menu_model.h"
#include "focal_xt3_stock_ids.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_row_key.h"
#include "xpp_menu_property.h"
#include "xpp_menu_entries.h"
#include <limits.h>
#include <string.h>

#define ROW_END (INT_MAX - 1) /* stock row-list end key */

/* FOCAL_XP4_PROPERTY_FN is UI_SETP_FUNC_SET, the property FUNCTION (Fn) SETTING's button rows share.
 * Each body's getter and applier read ui_info_fn_index: on the X-T3 5.11 (0x2dc) the getter
 * setp_effective_get case at 0x01d5a6cc and the applier case at 0x01d51cb4 read 0x018c8590 and map
 * it through 0x00ffa314 (button 0 is 0x2dc itself, buttons 1 to 15 are 0x2dd to 0x2eb); on the X-T4
 * 2.12 (0x416) getter case 0x02063da8 and applier case 0x02059fd8 read 0x01b7a24b; on the X-E4 2.01
 * (0x418) getter case 0x01fca930 and applier case 0x01fbfea0 read 0x01aefa68. */
/* UI_SETP_WB: the WHITE BALANCE row of the I.Q. tab, handed to stock (Focalized_xt3MenuStockAction). */
#ifndef FOCAL_XT3_MENU_WB_PROPERTY
#define FOCAL_XT3_MENU_WB_PROPERTY 0x28e
#endif
/* UI_SETP_WB_MOVIE: the WHITE BALANCE row of a movie menu that has a setting of its own (the X-S10's movie
 * position), handed to stock as the still row is. A body without one names nothing. */
#ifndef FOCAL_XT3_MENU_WB_MOVIE_PROPERTY
#define FOCAL_XT3_MENU_WB_MOVIE_PROPERTY FOCAL_XT3_MENU_WB_PROPERTY
#endif

/* lib/menu/xpp: run a mod's action row (an item with .activate and no values) by its row key. */
extern int xpp_menu_run_action_row(unsigned int key) __attribute__((weak));

enum {
    XT3_MENU_FIRST_TAB_KEY = FOCALIZED_XT3_KEY_IMAGE_QUALITY,
    XT3_MENU_ITEM_DISABLED = 2,     /* menucom_request's answer for an item that is not shown */
    XT3_MENU_ITEM_HIDDEN = 3,       /* its answer for a row stock's list builder counts out (the
                                       row count at 0x1b62590 drops them) */
    XT3_MENU_TITLE_WORD = 0,
    XT3_MENU_CAPTION_WORD = 1,
    XT3_MENU_VALUE_WORD = 2,
    XT3_MENU_GROUP_CAPTION_WORD = 2, /* a group's own table keeps the caption where a tab keeps
                                       the value caption: USER SETTING's records are
                                       {0x5d7, 0, caption, ...} */
    XT3_MENU_MAX_ROWS = 64,         /* MOVIE SETTING is the longest list, 34 rows */
    XT3_MENU_DESCRIPTION_WORD = 3,  /* a value record's description (FILM SIMULATION's) */
    XT3_MENU_ROW_WORD = 1,          /* a value record's row value: what stock's menu rows draw, an
                                       icon id (a GVFF badge) or a text id */
    XT3_DESCRIPTION_LINES = 3,      /* the most lines read of a message whose count is not known */
    XT3_COUNTED_LINES = 4,          /* and of one stock counts (PRO Neg. Std's on the X-T4 has four) */
    XT3_DESCRIPTION_LINE_BYTES = 128,
    XT3_MENU_ICON_WORD = 4,         /* a value record's picker icon id (FILM SIMULATION's) */
    XT3_MENU_ISO_AUTO_PROPERTY = FOCAL_XP4_PROPERTY_ISO_AUTO, /* ISO AUTO SETTING: AUTO1 to AUTO3, each opening a page */
    XT3_MENU_BUTTON_PROPERTY = FOCAL_XP4_PROPERTY_BUTTON, /* L1 to R4: one property, the open row picks the button */
    XT3_MENU_DATE_TIME_PROPERTY = FOCAL_XP4_PROPERTY_DATE_TIME, /* DATE/TIME: stock draws its own editor, not rows */
    XT3_MENU_FN_PROPERTY = FOCAL_XP4_PROPERTY_FN, /* Fn buttons: one property, the button is ui_info_fn_index */
    XT3_MENU_GROUP_PROPERTY = 9,    /* the property of a table that only groups rows */
    XT3_MESSAGE_ID_END = 0x1140,    /* UILIB message ids lie below this word */
    XT3_DYNAMIC_ID = 0xfe000000u,   /* stock dynamic string */
    XT3_STRING_POINTER_END = 0x04000000u, /* stock ASCII string pointers lie below this */
    XT3_ICON_ID = 0xff000000u,      /* stock icon ids; the words between are mod text */
    XT3_NARROW_ASCII_FIRST = 0xe100u, /* stock's narrow glyph for ASCII character c is U+E100 + c */
    XT3_MOD_ROW_KEY = XPP_MENU_ENTRY_ITEM, /* lib/menu/xpp: the framework's rows (entries, pages,
                                       placeholders) take keys from here; stock's lie below */
};

extern struct menu_table *menu_table_by_key(unsigned int key);
extern int menucom_request(unsigned int property, unsigned int item);
extern unsigned int menu_value_resource(unsigned int key, unsigned int property,
                                        unsigned int value, unsigned int field);
extern const unsigned char *flash_unit_record;
extern int menu_value_hidden(unsigned int key, unsigned int property, unsigned int value);
extern const unsigned short *uilib_text_resolve(unsigned int id, unsigned int line);
/* The count of lines of a message, where the body locates stock's reader of it. uilib_text_resolve answers a
 * line past the message's last with a line of the message stored after it. */
extern int uilib_text_lines(unsigned int id) __attribute__((weak, long_call));

/* A word below XT3_MESSAGE_ID_END is a message id, and a word above the dynamic id and below the
 * icons names mod text (lib/menu/xp4-text answers it). A word between the ids and the image's end
 * is a pointer to a stock string, read only when it is a number or the placeholder name
 * (Focalized_xt3StockStringText). Any other word (the dynamic string of the F-Log/HLG, 4K
 * and FULL HD output and RESIZE values) has no text here. */
static int xt3_resource_text(unsigned int resource, char *out, unsigned int capacity, unsigned int icon_first)
{
    if (!resource) return 0;
    if (resource >= XT3_MESSAGE_ID_END && resource < XT3_STRING_POINTER_END)
        return Focalized_xt3StockStringText((const char *)resource, out, capacity);
    if (resource >= XT3_MESSAGE_ID_END && (resource <= XT3_DYNAMIC_ID || resource >= XT3_ICON_ID))
        return 0;
    return Focal_StockText_decode(uilib_text_resolve(resource, 0), out, capacity, icon_first);
}

int Focalized_xt3ResourceText(unsigned int resource, char *out, unsigned int capacity)
{
    return xt3_resource_text(resource, out, capacity, 0);
}

/* Stock writes some digits and signs as narrow glyphs at U+E100 + the ASCII character (DR100%'s
 * 100%, SELF-TIMER's 2 SEC; decomp/mods/film-sims/NOTES.md); the X-T20's stock text reads them as
 * ASCII the same way. */
int Focalized_xt3ResourceAsciiText(unsigned int resource, char *out, unsigned int capacity)
{
    return xt3_resource_text(resource, out, capacity, XT3_NARROW_ASCII_FIRST);
}

/* The tabs the stock menu shows over REC: the rows of the REC tab table (RECMENU_TAB_TBL, the
 * parent of the I.Q. table; the PLAYMENU table is a row of another tab table, so playback's tab
 * is not among them) except those menucom_request(the tab table's property, the row's item)
 * answers 2, disabled (the answer the stock row-state rebuild at 0x1b63c70 reads per row). On
 * the emulated X-T3 5.11 the five I.Q. to MOVIE rows answer 0, SET UP answers 3 and MY MENU
 * without items answers 2. Read when the menu opens.
 *
 * A body whose movie position has a menu of its own (MOVIEMENU_TAB_TBL: the X-S10 3.11, whose
 * movie FILM SIMULATION is a setting of its own) names that menu's first tab table key and the
 * movie record mode as target facts (FOCALIZED_XT3_MOVIE_FIRST_TAB_KEY,
 * FOCAL_XT3_RECORD_MODE_MOVIE). While the record mode is the movie one the tabs are that tab
 * table's rows, as stock's MENU shows them there. A movie tab with no key of its own whose first
 * row is a REC tab's first row takes that REC tab's key, so it reads and acts as that tab: the
 * X-S10's movie SET UP is another header over the stock SET UP rows, and lib/menu repoints the REC
 * SET UP header at a copy with the FujiMod sections appended, so its rows pointer no longer
 * matches; their first rows (USER SETTING) do. */
static unsigned char xt3_shown_keys[FOCALIZED_XT3_TABS];
static unsigned int xt3_shown_count, xt3_shown_read;

#ifdef FOCALIZED_XT3_MOVIE_FIRST_TAB_KEY
extern volatile unsigned char input_record_mode;
#endif

#ifdef FOCAL_XT3_MY_MENU_FIRST_ITEM
/* Stock's MY MENU tab is a table of 16 rows that stock writes from the stored items each time its own menu shows
 * the tabs: my_menu_tab_fill(tab key, key of the table of all items, setting of the first item). A menu that
 * draws the tab itself asks for the same, or the tab holds the items of the last time stock's menu was open. */
extern void my_menu_tab_fill(unsigned int tab_key, unsigned int items_key, unsigned int first_item);

static void xt3_fill_my_menu(void)
{
#ifdef FOCALIZED_XT3_MOVIE_FIRST_TAB_KEY
    if (input_record_mode == FOCAL_XT3_RECORD_MODE_MOVIE) {
        my_menu_tab_fill(FOCAL_XT3_MY_MENU_MOVIE_TAB_KEY, FOCAL_XT3_MY_MENU_ITEMS_KEY, FOCAL_XT3_MY_MENU_MOVIE_FIRST_ITEM);
        return;
    }
#endif
    my_menu_tab_fill(FOCAL_XP4_TAB_MY_MENU, FOCAL_XT3_MY_MENU_ITEMS_KEY, FOCAL_XT3_MY_MENU_FIRST_ITEM);
}
#endif

static unsigned int xt3_first_tab_key(void)
{
#ifdef FOCALIZED_XT3_MOVIE_FIRST_TAB_KEY
    if (input_record_mode == FOCAL_XT3_RECORD_MODE_MOVIE) return FOCALIZED_XT3_MOVIE_FIRST_TAB_KEY;
#endif
    return XT3_MENU_FIRST_TAB_KEY;
}

/* The tab key of `table`, a row of the shown tab table whose first tab key is `first`; 0 for none. */
static unsigned int xt3_key_of_tab(unsigned int first, const struct menu_table *table)
{
    unsigned int key;
    for (key = XT3_MENU_FIRST_TAB_KEY; key < XT3_MENU_FIRST_TAB_KEY + FOCALIZED_XT3_TABS; ++key)
        if (menu_table_by_key(key) == table) return key;
    if (first == XT3_MENU_FIRST_TAB_KEY) return 0;
    for (key = first; key < first + FOCALIZED_XT3_TABS; ++key)
        if (menu_table_by_key(key) == table) return key;
    for (key = XT3_MENU_FIRST_TAB_KEY; key < XT3_MENU_FIRST_TAB_KEY + FOCALIZED_XT3_TABS; ++key) {
        const struct menu_table *rec = menu_table_by_key(key);
        if (rec && rec->rows && (int)table->rows[0].key != ROW_END &&
            rec->rows[0].key == table->rows[0].key && rec->rows[0].child == table->rows[0].child)
            return key;
    }
    return 0;
}

static void xt3_read_shown_tabs(void)
{
    const unsigned int first_key = xt3_first_tab_key();
    const struct menu_table *first = menu_table_by_key(first_key);
    const struct menu_table *tabs = first ? (const struct menu_table *)first->parent : 0;
    unsigned int key, row;
#ifdef FOCAL_XT3_MY_MENU_FIRST_ITEM
    xt3_fill_my_menu();
#endif
    xt3_shown_count = 0;
    xt3_shown_read = 1;
    if (!tabs || !tabs->rows) return;
    for (row = 0; row < FOCALIZED_XT3_TABS && (int)tabs->rows[row].key != ROW_END; ++row) {
        const struct menu_table *table = Focalized_xppRowChild(tabs, row);
        if (!table || !table->rows || !table->resources ||
            menucom_request(tabs->property, tabs->rows[row].key) == XT3_MENU_ITEM_DISABLED)
            continue;
        key = xt3_key_of_tab(first_key, table);
        if (key && xt3_shown_count < FOCALIZED_XT3_TABS) xt3_shown_keys[xt3_shown_count++] = (unsigned char)key;
    }
}

static unsigned int xt3_tab_key(unsigned int tab)
{
    if (!xt3_shown_read) xt3_read_shown_tabs();
    return tab < xt3_shown_count ? xt3_shown_keys[tab] : 0;
}

/* A row the stock row-state answer marks disabled draws dimmed. */
static int xt3_row_disabled(unsigned int property, unsigned int item)
{
    return Focalized_xppRowState(property, item) == XT3_MENU_ITEM_DISABLED;
}

/* A row stock's list builder (0x1b63c70) does not list: its row state is 3, which the list's row
 * count (0x1b62590, selector 0x44) subtracts, and it never takes the cursor. The two ADV. FILTER
 * SETTING rows of the SHOOTING page hold one such state at a time. lib/menu answers for its own rows:
 * 3 while HIDE FEATURES or the row's own rule hides it. */
static int xt3_row_hidden(unsigned int property, unsigned int item)
{
    const unsigned int state = (unsigned int)Focalized_xppRowState(property, item);
#ifdef FOCAL_XT3_MENU_FN_LIST_PROPERTY
    /* FUNCTION (Fn) SETTING's button list (UI_SETP_FUNCBUTTON): stock's screen lists only the rows whose state
     * is 0. On the X-S10 3.11 the table also holds row 0 (a Bluetooth pairing shortcut) and row 8 (caption
     * "__DUMMY__"), both state 2 and neither on stock's screen (REC, ISO, Q, Fn, T-Fn1 to T-Fn4, AE-L, AF-ON,
     * Fn-D). Drawn dimmed they were two rows that do nothing, the second with no caption. */
    if (property == FOCAL_XT3_MENU_FN_LIST_PROPERTY && state == XT3_MENU_ITEM_DISABLED) return 1;
#endif
    return state == XT3_MENU_ITEM_HIDDEN;
}

/* Stock's menu table kind of the pickers that apply the focused value as the cursor moves and
 * keep it on BACK (FILM SIMULATION, property 0x2fc, and the I.Q. tab's property 0x28e table of the
 * same kind; the film picker's BACK keeping the focused simulation was observed on the emulated
 * camera). The other pickers (kind 0, 4 and
 * 7 in the I.Q., AF/MF and SHOOTING tabs) apply on OK and restore on BACK. The X-E4 numbers the
 * same kinds one higher from the film picker on (its FILM SIMULATION table is kind 3). */
enum { XT3_MENU_LIVE_PICKER_KIND = FOCAL_XP4_MENU_LIVE_PICKER_KIND };

static int xt3_live_picker(const void *setting_table)
{
    return ((const struct menu_table *)setting_table)->kind == XT3_MENU_LIVE_PICKER_KIND;
}

/* Stock's menu table kinds of the settings that open a page of settings (POWER MANAGEMENT, the
 * AF-C and custom setting groups); kinds 0, 2 and 7 are pickers, grouped or not (FILM SIMULATION
 * is kind 2), and a kind 4 table of plain values is a picker as well: only one whose rows open
 * tables of their own is a page. The X-E4 numbers its SET UP sections, POWER MANAGEMENT among
 * them, kind 8. Its EDIT/SAVE CUSTOM SETTING group (UI_SETP_CUSTOM_SET_SAVE) and the CUSTOM n
 * page each slot opens (UI_SETP_CUSTOM_MENU: SAVE CURRENT SETTINGS, EDIT/CHECK, COPY, RESET,
 * EDIT CUSTOM NAME) are kind 10, the kind its long pickers (LANGUAGE, the Fn function lists)
 * share; among the kind 10 tables the REC tabs reach only those two have rows that open tables
 * (static scan of the X-E4 2.01 image). */
enum {
    XT3_MENU_PAGE_KIND = FOCAL_XP4_MENU_PAGE_KIND,
    XT3_MENU_PAGE_KIND_ALT = FOCAL_XP4_MENU_PAGE_KIND_ALT,
    XT3_MENU_PAGE_KIND_LIST = FOCAL_XP4_MENU_PAGE_KIND_LIST,
};

static int xt3_opens_page(const void *setting_table)
{
    unsigned int kind = ((const struct menu_table *)setting_table)->kind;
    return kind == XT3_MENU_PAGE_KIND || kind == XT3_MENU_PAGE_KIND_ALT || kind == XT3_MENU_PAGE_KIND_LIST;
}

extern unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int in,
                                unsigned int out);

/* The button ui_info_fn_index names for row `key` of the FUNCTION (Fn) SETTING list. Stock's own
 * list handler stores conv_lookup(the list table's property, its cursor's row key, 0, 1): word 0
 * of row `key` of the list's own conversion table. That is not the key: on the X-T3 5.11 (table
 * 0x1b, handlers 0x01c463a4 and 0x01c4b094) Fn1 to T-Fn1, keys 1 to 7, are buttons 0 to 6, the
 * captionless key 8 is 0x11 (no button) and T-Fn2 to R-DIAL, keys 9 to 14, are buttons 7 to 12.
 * Each body's handlers pass the property its list table carries (0x1d on the X-E4 2.01, X-T4 2.12
 * and X-S10 3.11, which store the byte at 0x01e9a584, 0x01f33c70 and in 0x01fd5c00), so the table
 * is read from the list, not named. */
static unsigned int xt3_fn_button(const struct menu_table *list, unsigned int key)
{
    return conv_lookup(list->property, key, 0, 1) & 0xff;
}

static const struct Focalized_XppMenuModel xt3_menu_model = {
    .first_tab_key = XT3_MENU_FIRST_TAB_KEY,
    .tab_key = xt3_tab_key,
    .tabs = FOCALIZED_XT3_TABS,
    .max_rows = XT3_MENU_MAX_ROWS,
    .group_property = XT3_MENU_GROUP_PROPERTY,
    .opens_page = xt3_opens_page,
    .title_word = XT3_MENU_TITLE_WORD,
    .caption_word = XT3_MENU_CAPTION_WORD,
    .value_word = XT3_MENU_VALUE_WORD,
    .group_caption_word = XT3_MENU_GROUP_CAPTION_WORD,
    .description_word = XT3_MENU_DESCRIPTION_WORD,
    .icon_word = XT3_MENU_ICON_WORD,
    .icon_only_choices = 1,
    .scale_word = XT3_MENU_ROW_WORD,
    .icon_resource_first = XT3_ICON_ID,
    .group_caption = 1,
    .use_menucom = 1,
    .unheld_picker = 1,
    .page_of_pages = 1,
    .page_picker_property = XT3_MENU_ISO_AUTO_PROPERTY,
    .editor_property = XT3_MENU_DATE_TIME_PROPERTY,
    .slot_property = XT3_MENU_BUTTON_PROPERTY,
    .fn_slot_property = XT3_MENU_FN_PROPERTY,
    .fn_button = xt3_fn_button,
    .text = Focalized_xt3ResourceText,
    .row_disabled = xt3_row_disabled,
    .row_hidden = xt3_row_hidden,
    .live_picker = xt3_live_picker,
};

unsigned int Focalized_xt3MenuTabCount(void)
{
    xt3_read_shown_tabs();
    return xt3_shown_count;
}

unsigned int Focalized_xt3MenuTabKey(unsigned int tab)
{
    return Focalized_xppMenuTabKey(&xt3_menu_model, tab);
}

unsigned int Focalized_xt3MenuRowCount(unsigned int tab)
{
    return Focalized_xppMenuRowCount(&xt3_menu_model, tab);
}

int Focalized_xt3MenuTabTitle(unsigned int tab, char *out, unsigned int capacity)
{
    return Focalized_xppMenuTabTitle(&xt3_menu_model, tab, out, capacity);
}

int Focalized_xt3MenuRow(unsigned int tab, unsigned int row, struct Focal_Row *out)
{
    return Focalized_xppMenuRow(&xt3_menu_model, tab, row, out);
}

unsigned int Focalized_xt3MenuRowProperty(unsigned int tab, unsigned int row)
{
    return Focalized_xppMenuRowProperty(&xt3_menu_model, tab, row);
}

unsigned int Focalized_xt3MenuListCount(unsigned int tab, const unsigned char *path,
                                        unsigned int depth)
{
    return depth ? Focalized_xppMenuListCount(&xt3_menu_model, tab, path, depth) :
                   Focalized_xppMenuRowCount(&xt3_menu_model, tab);
}

int Focalized_xt3MenuListRow(unsigned int tab, const unsigned char *path, unsigned int depth,
                             unsigned int row, struct Focal_Row *out)
{
    return Focalized_xppMenuListRow(&xt3_menu_model, tab, path, depth, row, out);
}

unsigned int Focalized_xt3MenuListProperty(unsigned int tab, const unsigned char *path,
                                           unsigned int depth, unsigned int row)
{
    return Focalized_xppMenuListProperty(&xt3_menu_model, tab, path, depth, row);
}

int Focalized_xt3MenuToggle(unsigned int tab, const unsigned char *path, unsigned int depth,
                            unsigned int row, unsigned int *property, unsigned int *checked)
{
    return Focalized_xppMenuToggle(&xt3_menu_model, tab, path, depth, row, property, checked);
}

static const struct menu_table *stock_list(unsigned int key, const unsigned char *path, unsigned int depth);

#ifdef FOCAL_XT3_FUNCTION_LOCK_LIST
/* Stores the record mode, focus mode and drive the function lock holds, as they are now. */
extern void function_lock_hold(void) __attribute__((weak, long_call));
#endif

/* A box of LOCK > FUNCTION SELECTION (a target's FOCAL_XT3_FUNCTION_LOCK_LIST names the list's setting): stock's
 * MENU/OK first stores what the lock holds, then flips the box. Without it a box that locks SHOOTING MODE while
 * SELECTED FUNCTION is on holds the mode of an earlier lock. */
int Focalized_xt3MenuToggleApply(unsigned int tab, const unsigned char *path, unsigned int depth,
                                 unsigned int row)
{
#ifdef FOCAL_XT3_FUNCTION_LOCK_LIST
    unsigned int key = xt3_tab_key(tab), property, checked;
    const struct menu_table *list = key && depth ? stock_list(key, path, depth) : 0;
    if (function_lock_hold && list && list->property == FOCAL_XT3_FUNCTION_LOCK_LIST &&
        Focalized_xt3MenuToggle(tab, path, depth, row, &property, &checked))
        function_lock_hold();
#endif
    return Focalized_xppMenuToggleApply(&xt3_menu_model, tab, path, depth, row);
}

/* Check-box lists whose DISP/BACK puts back every box changed since the list opened, while LEFT leaves the
 * list with the boxes as they are: a target names the settings of such lists
 * (FOCAL_XT3_MENU_CHECK_BOX_UNDO_LISTS, a list), and a body that names none keeps every box on both keys. On
 * the X-S10 3.11 (stock's own screens, read on a stock boot): LARGE INDICATORS DISP. SETTING > Expo. DISP.
 * (the list of UI_SETP 0x374: S-SPEED, APERTURE, Expo. Comp.(Digit), ISO). */
int Focalized_xt3MenuBoxesUndo(unsigned int tab, const unsigned char *path, unsigned int depth)
{
#ifdef FOCAL_XT3_MENU_CHECK_BOX_UNDO_LISTS
    static const unsigned short lists[] = {FOCAL_XT3_MENU_CHECK_BOX_UNDO_LISTS};
    unsigned int key = xt3_tab_key(tab), index;
    const struct menu_table *list = key && depth ? stock_list(key, path, depth) : 0;
    for (index = 0; list && index < sizeof lists / sizeof lists[0]; ++index)
        if (lists[index] == list->property) return 1;
#else
    (void)tab;
    (void)path;
    (void)depth;
#endif
    return 0;
}

unsigned int Focalized_xt3MenuListValueProperty(unsigned int tab, const unsigned char *path,
                                               unsigned int depth, unsigned int row)
{
    return Focalized_xppMenuListValueProperty(&xt3_menu_model, tab, path, depth, row);
}

int Focalized_xt3MenuFieldGroup(unsigned int tab, const unsigned char *path, unsigned int depth,
                                unsigned int row, struct Focalized_XppFields *out)
{
    return Focalized_xppMenuFieldGroup(&xt3_menu_model, tab, path, depth, row, out);
}

int Focalized_xt3MenuRowFields(unsigned int tab, const unsigned char *path, unsigned int depth,
                               unsigned int row, struct Focalized_XppFields *out)
{
    return Focalized_xppMenuRowFields(&xt3_menu_model, tab, path, depth, row, out);
}

/* MOUNT ADAPTOR SETTING's row reads the focal length of the lens in use on stock's menu (X-S10 3.11, read on
 * a stock boot: 21mm with LENS 1, 24mm with LENS 2). The setting is the list LENS 1 to LENS 6, whose key is
 * the lens in use; the focal lengths are no setting stock's getter answers (the three digit fields of FOCAL
 * LENGTH SETTING have no case in it) but sixteen-bit numbers of millimetres in the live settings, one a
 * lens, which a target locates with the list's setting: FOCAL_XT3_MOUNT_ADAPTOR_PROPERTY and
 * FOCAL_XT3_MOUNT_ADAPTOR_FOCAL_LENGTHS (X-S10 3.11: 0x13d, and 0x01b60604, where stock's stored-settings
 * getter reads LENS 1's live focal length: 0x0113f924). The millimetres of the lens in use when `property`
 * is that setting, else 0. */
unsigned int Focalized_xt3MenuMountFocalLength(unsigned int property)
{
#if defined(FOCAL_XT3_MOUNT_ADAPTOR_PROPERTY) && defined(FOCAL_XT3_MOUNT_ADAPTOR_FOCAL_LENGTHS)
    unsigned int lens;
    if (property != FOCAL_XT3_MOUNT_ADAPTOR_PROPERTY) return 0;
    lens = Focalized_xppShownKey(property);
    return lens < 6u ? ((const volatile unsigned short *)FOCAL_XT3_MOUNT_ADAPTOR_FOCAL_LENGTHS)[lens] : 0;
#else
    (void)property;
    return 0;
#endif
}

int Focalized_xt3FieldText(const struct Focalized_XppField *field, unsigned int rank, char *out,
                           unsigned int capacity)
{
    return Focalized_xppFieldText(&xt3_menu_model, field, rank, out, capacity);
}

unsigned int Focalized_xt3FieldResource(const struct Focalized_XppField *field, unsigned int rank)
{
    return Focalized_xppFieldResource(&xt3_menu_model, field, rank);
}

unsigned int Focalized_xt3MenuGrainResource(const struct Focalized_XppFields *fields)
{
    /* The keys of both lists: ROUGHNESS 0 STRONG, 1 WEAK, 2 OFF; SIZE 0 LARGE, 1 SMALL. */
    enum { XT3_GRAIN_STRENGTHS = 2, XT3_GRAIN_SIZES = 2 };
    unsigned int strength, size;
    int rank;
    if (!FOCAL_XT3_ICON_GRAIN || fields->count != 2 || fields->field[0].property != FOCAL_XP4_PROPERTY_GRAIN_ROUGHNESS)
        return 0;
    strength = Focalized_xppShownKey(fields->field[0].property);
    size = Focalized_xppShownKey(fields->field[1].property);
    if (strength < XT3_GRAIN_STRENGTHS && size < XT3_GRAIN_SIZES)
        return FOCAL_XT3_ICON_GRAIN + strength * XT3_GRAIN_SIZES + size;
    rank = Focalized_xppFieldRank(&fields->field[0], strength);
    return rank < 0 ? 0 : Focalized_xt3FieldResource(&fields->field[0], (unsigned int)rank);
}

/* The list `path` names below tab key `key`, or 0: each step takes row path[i]'s child. */
static const struct menu_table *stock_list(unsigned int key, const unsigned char *path,
                                           unsigned int depth)
{
    const struct menu_table *table = menu_table_by_key(key);
    unsigned int level, at;
    for (level = 0; table && level < depth; ++level) {
        if (!table->rows) return 0;
        at = Focalized_xppRawRow(&xt3_menu_model, table, path[level]);
        if (at == UINT_MAX) return 0;
        table = Focalized_xppRowChild(table, at);
    }
    return table && table->rows ? table : 0;
}

/* Pickers whose choices stock fills from live data, so the table's choice rows hold no captions
 * (every choice reads "-" in the tree). Stock draws them; Focal hands the row off. A picker with
 * only static icon or number choices (TRACKING SENSITIVITY, AF SPEED, AREA SETTING) is not here. */
/* The numbers are the X-T3 5.11 setting ids (UI_SETP_MYMENU, UI_SETP_FOLDER_NAME_SELECT,
 * UI_SETP_PAIRING_SELECT, UI_SETP_PAIRING_DELETE, UI_SETP_BT_DEVICE_LIST, UI_SETP_WILESS_PCSAVE_CANCEL,
 * UI_SETP_PLAY_PHOTOBOOK, UI_SETP_PLAY_PC_SAVE); a target whose setting enum differs names its own
 * as target defines (the X-S10: decomp/mods/targets/xs10-311.json). */
#ifndef FOCAL_XT3_LIST_MY_MENU
#define FOCAL_XT3_LIST_MY_MENU 622
#endif
#ifndef FOCAL_XT3_LIST_SELECT_FOLDER
#define FOCAL_XT3_LIST_SELECT_FOLDER 1445
#endif
#ifndef FOCAL_XT3_LIST_PAIRING_SELECT
#define FOCAL_XT3_LIST_PAIRING_SELECT 285
#endif
#ifndef FOCAL_XT3_LIST_PAIRING_DELETE
#define FOCAL_XT3_LIST_PAIRING_DELETE 286
#endif
#ifndef FOCAL_XT3_LIST_BT_DEVICES
#define FOCAL_XT3_LIST_BT_DEVICES 309
#endif
#ifndef FOCAL_XT3_LIST_PC_SAVE_DELETE
#define FOCAL_XT3_LIST_PC_SAVE_DELETE 399
#endif
#ifndef FOCAL_XT3_LIST_PLAY_PHOTOBOOK
#define FOCAL_XT3_LIST_PLAY_PHOTOBOOK 1326
#endif
#ifndef FOCAL_XT3_LIST_PLAY_PC_SAVE
#define FOCAL_XT3_LIST_PLAY_PC_SAVE 1315
#endif
static const struct {
    unsigned int property;
    const char *what;
} xt3_runtime_lists[] = {
    {FOCAL_XT3_LIST_MY_MENU, "MY MENU: RANK ITEMS and REMOVE ITEMS, the 16 slots of the user's MY MENU"},
    {FOCAL_XT3_LIST_SELECT_FOLDER, "SELECT FOLDER: the folders on the SD card"},
    {FOCAL_XT3_LIST_PAIRING_SELECT, "Bluetooth: SELECT PAIRING DESTINATION, the registered devices"},
    {FOCAL_XT3_LIST_PAIRING_DELETE, "Bluetooth: DELETE PAIRING REG., the registered devices"},
    {FOCAL_XT3_LIST_BT_DEVICES, "Bluetooth DEVICE LIST: up to 16 registered devices"},
    {FOCAL_XT3_LIST_PC_SAVE_DELETE, "PC AUTO SAVE: DELETE REGISTERED DESTINATION PC, the registered PCs"},
    {FOCAL_XT3_LIST_PLAY_PHOTOBOOK, "PLAYBACK: PHOTOBOOK ASSIST, the user's photobooks"},
    {FOCAL_XT3_LIST_PLAY_PC_SAVE, "PLAYBACK: PC AUTO SAVE, the registered PCs"},
    /* Not live data: SLOT 1 / SLOT 2 are commands, so Focal applying the key did nothing; stock's
     * own OK opens its FORMAT OK? confirm and progress screen. */
    {87, "SET UP: USER SETTING > FORMAT, the card slots"},
};

/* Lists stock runs itself though their tables read as a Focal group or picker: a target names the settings
 * of such tables (FOCAL_XT3_MENU_STOCK_LISTS, a list), and a body that names none hands nothing more over.
 * On the X-S10 3.11 (stock's own screens, read on a stock boot):
 * - AF RANGE LIMITER (UI_SETP_FOCUS_LIMIT): a list of OFF, CUSTOM, PRESET1 and PRESET2 whose OK chooses the
 *   row; three rows also carry a confirmation table. As a Focal group OFF had nothing to open, so OK did
 *   nothing, and stock's dependency check refuses every value of the setting outside its own list.
 * - USER SETTING > RESET (UI_SETP_RESET_CATEGORY): STILL MENU RESET, MOVIE MENU RESET, SET-UP RESET and
 *   INITIALIZE are commands with stock's own confirmation, not values of a setting. As a Focal picker the row
 *   showed "STILL MENU RESET" as if it were a value, and choosing one did nothing.
 * - USER SETTING > TIME DIFFERENCE (UI_SETP_WORLDSELECT): a list of HOME and LOCAL whose OK chooses the row;
 *   LOCAL also carries a table of its own. As a Focal group OK on HOME did nothing.
 * - CONNECTION SETTING > CONNECTION MODE (UI_SETP_PCSHOOT_MODE): stock's own popup stores the mode. As a
 *   Focal picker every choice was refused (stock's dependency check allows none of them as a plain value),
 *   so the mode could not be changed.
 * - CONNECTION SETTING > INFORMATION (UI_SETP_PCSHOOT_CHECK): a table with no rows below a tab; stock shows
 *   the MAC, Bluetooth and IP addresses. OK did nothing.
 * - AE BKT SETTING > 1 FRAME/CONTINUOUS (UI_SETP_AE_BKT_SHOT_TYPE) and SEQUENCE SETTING
 *   (UI_SETP_AE_BKT_SEQUENCE): stock's apply of a row also sets UI_SETP_FLASH_TEST_LIGHT_STOP (0x7b8) to 1,
 *   and stock's menu puts it back to 0 when its list closes (the same pair of menu events brackets its
 *   FRAMES/STEP screen). As a Focal picker the chosen row was stored but nothing put the flag back.
 * - MOUNT ADAPTOR SETTING (UI_SETP_MNT_ADPT): a list of LENS 1 to LENS 6 whose cursor row is itself a
 *   setting, the lens in use, and every row opens the same table of that lens's settings. Stock's setters
 *   of those settings store per lens, at the lens in use. As a Focal page of six groups the rows Focal
 *   ran itself (DISTORTION CORRECTION, PERIPHERAL ILLUMINATION CORRECTION) never chose the lens: their
 *   pickers read and store at the lens in use, whichever LENS row they were opened under.
 * - NETWORK SETTING > WIRELESS IP ADDRESS SETTING (UI_SETP_ADDRESS_SETTING): AUTO or MANUAL, stored as the cursor
 *   moves; MANUAL opens IP ADDRESS, NETMASK and GATEWAY ADDRESS, three rows that open one page of four numbers.
 *   The list is as deep as a Focal page goes, so OK on either row did nothing and no address could be set.
 * - FULL HD HIGH SPEED REC (UI_SETP_HS_MOVIE_MODE: ON, OFF): a list whose cursor row is the setting; ON
 *   also opens the high speed frame rates. As a Focal page OK on ON opened stock's list with high speed
 *   recording already switched on, and OK on OFF did nothing, so it could not be switched off there.
 * - TIME CODE SETTING > START TIME SETTING (UI_SETP_TIMECODE_RECTIME_SET: MANUAL INPUT, CURRENT TIME, RESET):
 *   commands, not values of a setting. Stock's list sets the time code from the clock on CURRENT TIME and asks
 *   START TIME RESET OK? before RESET clears it. As a Focal page the two rows opened nothing, so OK did
 *   nothing.
 * - AF-C CUSTOM SETTINGS of the still menu (UI_SETP_AFC_SET_CALL: SET 1 to SET 6): stock's own screen names each
 *   set, shows its picture and its three values, stores the set its cursor moves to and puts the opening set
 *   back on BACK; MENU/OK on SET 6 opens the editor of its three values. The table reads as a page of six
 *   pages captioned 1 to 6: as a Focal page nothing named a set or marked the one in use, OK on a number
 *   stored the set and then walked into stock's menu, and SET 6 could not be edited.
 * - INTERVAL TIMER SHOOTING (UI_SETP_INTERVAL): MENU/OK in stock's screen of the interval and the number of
 *   times opens START WAITING TIME, whose MENU/OK starts the run. As a Focal field editor OK stored the
 *   numbers and went back to the list, so no run could be started.
 * - USER SETTING > SENSOR CLEANING (UI_SETP_DUST_REDUCTION): a list of OK, WHEN SWITCHED ON and WHEN SWITCHED OFF.
 *   MENU/OK on OK starts the cleaning. As a Focal page that row opened nothing, so OK did nothing.
 * - CONNECTION SETTING > RESET WIRELESS SETTING (UI_SETP_WILESS_COM_INIT): a table with no rows below a tab, as
 *   INFORMATION; stock asks RESET WIRELESS SETTINGS TO DEFAULT?. OK did nothing.
 * - USER SETTING > AREA SETTING (UI_SETP_TIMEZONE_HOME): stock's own screen, a world map with DAYLIGHT SAVINGS
 *   below it; LEFT and RIGHT store the area at once, BACK puts it back. As a Focal page the area was a list
 *   of 38 rows with no readable name, and stock's dependency check refused every one of them, so the home
 *   area could not be set.
 * - USER SETTING > MY MENU SETTING of the movie menu > RANK ITEMS and REMOVE ITEMS (UI_SETP_MYMENU_MOVIE): lists
 *   of the items chosen, whose rows open nothing. Their rows have no caption until stock draws the list and names
 *   them; from then on the rule for uncaptioned pages below no longer holds: OK on RANK ITEMS did nothing, and
 *   REMOVE ITEMS asked CANCEL or REMOVE of no item. The still menu's lists are FOCAL_XT3_LIST_MY_MENU.
 * - PRINTER SETTING > PRINTER CONNECTION SETTING (UI_SETP_INSTAX_CONNECT_SETTING): Wi-Fi CONNECTION and Bluetooth
 *   CONNECTION of an instax printer. Stock's page says below the rows which printers take which; the Focal page had
 *   no such text. Bluetooth CONNECTION opens a page one level below the deepest Focal page
 *   (FOCALIZED_XPP_MENU_DEPTH), so OK on it did nothing. */
static int xt3_stock_list(unsigned int property)
{
#ifdef FOCAL_XT3_MENU_STOCK_LISTS
    static const unsigned short lists[] = {FOCAL_XT3_MENU_STOCK_LISTS};
    unsigned int index;
    for (index = 0; index < sizeof lists / sizeof lists[0]; ++index)
        if (lists[index] == property) return 1;
#else
    (void)property;
#endif
    return 0;
}

/* Lists whose cursor row is the setting and whose rows may open a second list, kept as a Focal page: a target
 * names the settings of such lists (FOCAL_XT3_MENU_ROW_CHOICE_LISTS, a list), and a body that names none has
 * none. On the X-S10 3.11 (stock's own screens, read on a stock boot): FACE/EYE DETECTION SETTING
 * (UI_SETP_FACEDETECT and its movie twin: FACE DETECTION ON with the eye setting, OFF), MF ASSIST
 * (UI_SETP_MF_ASSIST and its movie twin: STANDARD, DIGITAL SPLIT IMAGE and FOCUS PEAK HIGHLIGHT with their
 * colours, DIGITAL MICROPRISM), EVF BRIGHTNESS (UI_SETP_EVF_CONTROL: AUTO, MANUAL with the brightness) and the
 * movie menu's INTERNAL and EXTERNAL MIC LEVEL ADJUSTMENT (AUTO, MANUAL with the level, OFF). Stock's list
 * stores the row its cursor moves to and BACK puts the opening row back; MENU/OK keeps it, and so does
 * entering the row's second list (MENU/OK or RIGHT). As a plain Focal page a row with a second list opened
 * only that list and a row without one did nothing, so the setting itself (detection on or off, the assist in
 * use, automatic or manual) could not be chosen. The page keeps stock's rows and opens on the row the list
 * holds; the screen applies the row at the keys that keep it on stock (Focalized_xt3MenuRowChoice), so BACK
 * before them stores nothing.
 * EDIT/SAVE QUICK MENU (UI_SETP_Q_MENU_SLOT and its movie twin: 16, 12, 8 and 4 SLOTS) is such a list whose
 * every row opens a screen of stock's own, the Q menu editor of that slot count: the screen hands the row to
 * stock, whose list stores the count as its cursor reaches the row. As a plain page it opened on 16 SLOTS
 * whatever the Q menu held and marked no row. */
static int xt3_row_choice_list(unsigned int property)
{
#ifdef FOCAL_XT3_MENU_ROW_CHOICE_LISTS
    static const unsigned short lists[] = {FOCAL_XT3_MENU_ROW_CHOICE_LISTS};
    unsigned int index;
    for (index = 0; index < sizeof lists / sizeof lists[0]; ++index)
        if (lists[index] == property) return 1;
#else
    (void)property;
#endif
    return 0;
}

static unsigned int xt3_row_choice_held(const struct menu_table *list);

int Focalized_xt3MenuRowChoice(unsigned int tab, const unsigned char *path, unsigned int depth,
                               unsigned int row, struct Focalized_Xt3RowChoice *out)
{
    const struct menu_table *list, *child;
    unsigned int key = xt3_tab_key(tab), at, held;
    if (!key || !depth) return 0;
    list = stock_list(key, path, depth);
    if (!list || !xt3_row_choice_list(list->property)) return 0;
    at = Focalized_xppRawRow(&xt3_menu_model, list, row);
    if (at == UINT_MAX) return 0;
    child = Focalized_xppRowChild(list, at);
    held = xt3_row_choice_held(list);
    out->table = list->index;
    out->property = list->property;
    out->key = (unsigned int)list->rows[at].key;
    out->held = held == out->key;
    out->opens = child && child->rows && (int)child->rows[0].key != ROW_END;
    return 1;
}

/* The key such a list holds: the row stock's own list opens on. */
static unsigned int xt3_row_choice_held(const struct menu_table *list)
{
    unsigned int held = Focalized_xppListedKey(list->index, list->property);
    return (int)held == ROW_END ? Focalized_xppShownKey(list->property) : held;
}

/* The table with rows that row `row` of the list `path` names opens, or 0. */
static const struct menu_table *xt3_row_list(unsigned int tab, const unsigned char *path, unsigned int depth,
                                             unsigned int row)
{
    unsigned int key = xt3_tab_key(tab), at;
    const struct menu_table *table = !key ? 0 : depth ? stock_list(key, path, depth) : menu_table_by_key(key);
    const struct menu_table *list;
    if (!table || !table->rows) return 0;
    at = Focalized_xppRawRow(&xt3_menu_model, table, row);
    if (at == UINT_MAX) return 0;
    list = Focalized_xppRowChild(table, at);
    return list && list->rows ? list : 0;
}

/* Stock's row-value reader (UILIB 0x039431d0 on the X-S10 3.11, static) draws no value on a row whose list holds
 * a row that opens a table of its own, except for the settings it names and those it has a case of its own for.
 * Such a list is a page of settings, and the key it holds is only where its cursor was: FOCUS LEVER SETTING
 * holds PUSH or TILT, each a list of its own, and stock's row shows no value (read on a stock boot), where the
 * page drew PUSH, the row word of the held row. The settings the reader names are lists whose held row is the
 * value (WHITE BALANCE, FACE/EYE DETECTION SETTING, EDIT/SAVE QUICK MENU). A target names the settings that
 * keep their row word (FOCAL_XT3_MENU_HELD_PAGE_VALUES, a list); a body that names none keeps every row word.
 * FILM SIMULATION is one of stock's own cases: ACROS and MONOCHROME open the list of their filters, a live
 * picker as the films' own, and the row word of the filter in use is the row's value.
 * 1 when the row word of the row is no value of the row. */
int Focalized_xt3MenuHeldRowPage(unsigned int tab, const unsigned char *path, unsigned int depth, unsigned int row)
{
#ifdef FOCAL_XT3_MENU_HELD_PAGE_VALUES
    static const unsigned short named[] = {FOCAL_XT3_MENU_HELD_PAGE_VALUES};
    const struct menu_table *list = xt3_row_list(tab, path, depth, row);
    unsigned int at, held;
    if (!list) return 0;
    for (at = 0; at < sizeof named / sizeof named[0]; ++at)
        if (named[at] == list->property) return 0;
    held = xt3_row_choice_held(list);
    for (at = 0; at < XT3_MENU_MAX_ROWS && (int)list->rows[at].key != ROW_END; ++at)
        if ((unsigned int)list->rows[at].key == held) {
            const struct menu_table *second = Focalized_xppRowChild(list, at);
            return second && !(xt3_live_picker(list) && xt3_live_picker(second));
        }
#else
    (void)tab, (void)path, (void)depth, (void)row;
#endif
    return 0;
}

/* Lists whose held row that opens a second list shows that list's value, though the held row has a word of its
 * own: a case of the setting's own in stock's row-value reader. A target names them
 * (FOCAL_XT3_MENU_SECOND_LIST_VALUES, a list). On the X-T4 2.12 MULTI EXPOSURE (UI_SETP_MULTI_EXPO 0x4e7: the
 * reader's case at 0x039d4cb4 draws the word of UI_SETP_MULTI_EXPO_SETTING 0x5ba, the exposure mode, while the
 * setting is ON; static). On a disabled row (state 2) that case draws the held row's own word or, for some values of
 * settings 0x371 and 0x5c6, nothing, and never the mode: Focal draws nothing there. */
static int xt3_second_list_value(unsigned int property)
{
#ifdef FOCAL_XT3_MENU_SECOND_LIST_VALUES
    static const unsigned short lists[] = {FOCAL_XT3_MENU_SECOND_LIST_VALUES};
    unsigned int index;
    for (index = 0; index < sizeof lists / sizeof lists[0]; ++index)
        if (lists[index] == property) return 1;
#else
    (void)property;
#endif
    return 0;
}

/* Whether a tab's or list's row is disabled, by stock's row state. */
static int xt3_list_row_disabled(unsigned int tab, const unsigned char *path, unsigned int depth, unsigned int row)
{
    const unsigned int key = xt3_tab_key(tab);
    const struct menu_table *table = !key ? 0 : depth ? stock_list(key, path, depth) : menu_table_by_key(key);
    const unsigned int at = table && table->rows ? Focalized_xppRawRow(&xt3_menu_model, table, row) : UINT_MAX;
    return at != UINT_MAX && xt3_row_disabled(table->property, (unsigned int)table->rows[at].key);
}

/* What stock's row draws as the value of such a list, or of a row-choice list while the row it holds has no row
 * word of its own and opens a second list: the row word of the value that second list holds (the eye setting's
 * icon while FACE DETECTION ON is held, the level while MANUAL is; read on a stock boot of the X-S10 3.11). 0 for
 * any other row, and while the held row has a row word (OFF, STD, AUTO: the list's own value record answers). */
unsigned int Focalized_xt3MenuRowChoiceResource(unsigned int tab, const unsigned char *path, unsigned int depth,
                                                unsigned int row)
{
    const struct menu_table *list = xt3_row_list(tab, path, depth, row), *second;
    unsigned int at, held, second_value;
    if (!list) return 0;
    second_value = (unsigned int)xt3_second_list_value(list->property);
    if (!second_value && !xt3_row_choice_list(list->property)) return 0;
    if (second_value && xt3_list_row_disabled(tab, path, depth, row)) return 0;
    held = xt3_row_choice_held(list);
    for (at = 0; at < XT3_MENU_MAX_ROWS && (int)list->rows[at].key != ROW_END; ++at) {
        if ((unsigned int)list->rows[at].key != held) continue;
        second = Focalized_xppRowChild(list, at);
        if (!second || !second->rows || !second->resources) return 0;
        if (!second_value && list->resources && list->resources[at].words[XT3_MENU_ROW_WORD]) return 0;
        held = Focalized_xppShownKey(second->property);
        for (at = 0; at < XT3_MENU_MAX_ROWS && (int)second->rows[at].key != ROW_END; ++at)
            if ((unsigned int)second->rows[at].key == held) return second->resources[at].words[XT3_MENU_ROW_WORD];
        return 0;
    }
    return 0;
}

enum { XT3_WB_PROPERTY = FOCAL_XT3_MENU_WB_PROPERTY }; /* WHITE BALANCE (recipes/xp4/fields.c P_WB) */
enum { XT3_WB_MOVIE_PROPERTY = FOCAL_XT3_MENU_WB_MOVIE_PROPERTY };
static int xt3_runtime_list(unsigned int property)
{
    unsigned int index;
    for (index = 0; index < sizeof xt3_runtime_lists / sizeof *xt3_runtime_lists; ++index)
        if (xt3_runtime_lists[index].property == property) return 1;
    return 0;
}

/* The header stock's menu opens for the tab the page reads under `key`, and that header's row in the
 * tab table stock shows now (xt3_first_tab_key: the movie menu's at the movie position). They are the
 * key's own table and its parent, except for a movie tab that took a REC tab's key (xt3_key_of_tab:
 * the X-S10's movie SET UP, another header over the stock SET UP rows): stock's menu opens the movie
 * header below the movie tab table there, never the REC ones. 0 when the shown tab table has no such
 * tab. */
static const struct menu_table *xt3_shown_header(unsigned int key, const struct menu_table **rail,
                                                 unsigned int *rail_row)
{
    const unsigned int first_key = xt3_first_tab_key();
    const struct menu_table *first = menu_table_by_key(first_key);
    const struct menu_table *tabs = first ? (const struct menu_table *)first->parent : 0;
    unsigned int index;
    if (!tabs || !tabs->rows) return 0;
    for (index = 0; (int)tabs->rows[index].key != ROW_END; ++index) {
        const struct menu_table *header = (const struct menu_table *)tabs->rows[index].child;
        if (!header || !header->rows) continue;
        if (header != menu_table_by_key(key) && xt3_key_of_tab(first_key, header) != key) continue;
        *rail = tabs;
        *rail_row = (unsigned int)tabs->rows[index].key;
        return header;
    }
    return 0;
}

/* The way stock's menu reaches row `row` of the list `path` names below tab key `key`: the tab's
 * row in the tab table stock shows, each table on the path with the row taken there, then the
 * list's table and the row. The rows are read from the key's own table, as the page lists them; the
 * first table of the route is the header stock opens (xt3_shown_header), which must hold the row
 * taken there. 0 when a table is missing. */
static int xt3_stock_route(unsigned int key, const unsigned char *path, unsigned int depth,
                           unsigned int row, struct Focalized_Xt3StockRoute *route)
{
    const struct menu_table *table = menu_table_by_key(key);
    const struct menu_table *rail = 0, *shown;
    unsigned int level, index;
    if (!table || depth + 2u > FOCALIZED_XT3_STOCK_ROUTE_LEVELS) return 0;
    shown = xt3_shown_header(key, &rail, &route->row[0]);
    if (!shown) return 0;
    route->table[0] = rail;
    for (level = 0; level <= depth; ++level) {
        unsigned int at;
        if (!table || !table->rows) return 0;
        at = Focalized_xppRawRow(&xt3_menu_model, table, level < depth ? path[level] : row);
        if (at == UINT_MAX) return 0;
        route->table[level + 1u] = level ? table : shown;
        route->row[level + 1u] = (unsigned int)table->rows[at].key;
        if (!level && shown != table) { /* the header stock opens lists the row too */
            for (index = 0; (int)shown->rows[index].key != ROW_END; ++index)
                if (shown->rows[index].key == table->rows[at].key) break;
            if ((int)shown->rows[index].key == ROW_END) return 0;
        }
        table = Focalized_xppRowChild(table, at);
    }
    route->count = depth + 2u;
    return 1;
}

/* 1 when stock runs the row itself (see below); the route is filled when asked for. */
static int xt3_stock_row(unsigned int key, const unsigned char *path, unsigned int depth,
                         unsigned int row, struct Focalized_Xt3StockRoute *route)
{
    return !route || xt3_stock_route(key, path, depth, row, route);
}

/* lib/menu/xpp: declared in its header only with a card layout, defined for every card. */
const struct xpp_menu_item *xpp_menu_item_of_row_key(unsigned int key);
/* The command rows OK has run: their count and the latest one's item. Walkthrough coverage reads it. */
volatile unsigned int Focalized_xt3MenuCommandRuns[2];

/* The key of a row a mod declared, or 0 for a stock row. */
static unsigned int xt3_mod_row_key(unsigned int tab, const unsigned char *path, unsigned int depth,
                                    unsigned int row)
{
    const struct menu_table *table;
    unsigned int key = xt3_tab_key(tab), at;
    if (!key) return 0;
    table = depth ? stock_list(key, path, depth) : menu_table_by_key(key);
    if (!table || !table->rows) return 0;
    at = Focalized_xppRawRow(&xt3_menu_model, table, row);
    if (at == UINT_MAX || (unsigned int)table->rows[at].key < XT3_MOD_ROW_KEY) return 0;
    return (unsigned int)table->rows[at].key;
}

const struct xpp_menu_item *Focalized_xt3MenuRowItem(unsigned int tab, const unsigned char *path,
                                                     unsigned int depth, unsigned int row)
{
    const unsigned int key = xt3_mod_row_key(tab, path, depth, row);
    return key ? xpp_menu_item_of_row_key(key) : 0;
}

void Focalized_xt3MenuPageOpens(unsigned int tab, const unsigned char *path, unsigned int depth, unsigned int row)
{
    const struct xpp_menu_item *item = Focalized_xt3MenuRowItem(tab, path, depth, row);
    if (item && item->page) xpp_menu_refresh_committed_page(item);
}

/* A mod's command row (lib/menu/xpp's action row: an .activate and no values or page, as BACK UP
 * INTERNAL FLASH): OK runs its .activate, as stock's menu does with event 0x10. 1 when it ran. */
int Focalized_xt3MenuModCommand(unsigned int tab, const unsigned char *path, unsigned int depth,
                                unsigned int row)
{
    const unsigned int key = xt3_mod_row_key(tab, path, depth, row);
    const struct xpp_menu_item *item;
    if (!key || !xpp_menu_run_action_row) return 0;
    item = xpp_menu_item_of_row_key(key);
    if (!xpp_menu_run_action_row(key)) return 0;
    Focalized_xt3MenuCommandRuns[1] = (unsigned int)(uintptr_t)item;
    ++Focalized_xt3MenuCommandRuns[0];
    return 1;
}

int Focalized_xt3MenuStockAction(unsigned int tab, const unsigned char *path, unsigned int depth,
                                 unsigned int row, struct Focalized_Xt3StockRoute *route)
{
    const struct menu_table *table, *child;
    unsigned int key = xt3_tab_key(tab), at;
    if (!key) return 0;
    table = depth ? stock_list(key, path, depth) : menu_table_by_key(key);
    if (!table || !table->rows || (!depth && !table->resources)) return 0;
    at = Focalized_xppRawRow(&xt3_menu_model, table, row);
    if (at == UINT_MAX) return 0;
    child = Focalized_xppRowChild(table, at);
    /* A table of kind 0 that lists no rows is an action stock runs itself (WIRELESS COMMUNICATION). */
    if (!child) return 0;
    /* A mod row (RECIPES, ASPECT RATIO, ...) also has a 0-row child; it is never stock's. */
    if ((unsigned int)table->rows[at].key >= XT3_MOD_ROW_KEY) return 0;
    /* DATE/TIME is Focal's own editor (the model's editor_property), though its rows carry no caption,
     * like the stock screens handed over below. */
    if (child->property == XT3_MENU_DATE_TIME_PROPERTY) return 0;
#ifdef FOCAL_XT3_STOCK_CUSTOM_MENU_PROPERTY
    /* EDIT/SAVE CUSTOM SETTING on a body whose page lists the functions first (X-S10: SAVE CURRENT
     * SETTINGS, EDIT/CHECK SETTING, AUTO UPDATE SETTING, EDIT CUSTOM NAME, RESET, each then CUSTOM
     * 1-4): stock's own screens ask for the confirmation and write the bank. The custom-bank code
     * below is the X-T3's (bank first), and through the generic rows OK stored nothing. */
    if (child->property == FOCAL_XT3_STOCK_CUSTOM_MENU_PROPERTY) return xt3_stock_row(key, path, depth, row, route);
#endif
    /* A live-data picker (xt3_runtime_lists) is stock's at any depth. */
    if (xt3_runtime_list(child->property)) return xt3_stock_row(key, path, depth, row, route);
    /* So is a list the body names as stock's own (xt3_stock_list). */
    if (xt3_stock_list(child->property)) return xt3_stock_row(key, path, depth, row, route);
    /* WHITE BALANCE on a tab: stock's list, whose OK opens its WB SHIFT grid (the Focal picker
     * sets the mode only, so no shift could be set). The custom setting page's row stays Focal's. */
    if (!depth && (child->property == XT3_WB_PROPERTY || child->property == XT3_WB_MOVIE_PROPERTY))
        return xt3_stock_row(key, path, depth, row, route);
    /* Below a tab, a table of kind 0 whose rows each open a table of their own (WIRELESS ACCESS
     * POINT SETTING, PC AUTO SAVE SETTING) is a screen stock draws itself. */
    if (depth) {
        /* A page table with no rows (PAIRING REGISTRATION, REGULATORY, DISP and DELETE COPYRIGHT
         * INFO) is a screen stock runs itself: Focal has nothing to draw, and OK did nothing. */
        if (child->kind == XT3_MENU_PAGE_KIND && (!child->rows || (int)child->rows[0].key == ROW_END))
            return xt3_stock_row(key, path, depth, row, route);
        if (!child->rows || (int)child->rows[0].key == ROW_END || !child->rows[0].child) return 0;
        /* A page whose rows carry no caption (MY MENU SETTING's ADD ITEMS: stock names its
         * categories while it draws them) is also stock's. */
        if (child->kind != 0 && (!child->resources || child->resources[0].words[XT3_MENU_CAPTION_WORD] ||
                                 child->resources[0].words[XT3_MENU_GROUP_CAPTION_WORD]))
            return 0;
        return xt3_stock_row(key, path, depth, row, route);
    }
    /* A page of rows with no caption (FLASH FUNCTION SETTING) is a screen stock draws itself: its
     * rows are flash unit settings, shown on stock's own panel. A group of fields (MOVIE MODE,
     * INTERVAL TIMER SHOOTING: kind 6) has uncaptioned rows too, but Focal's field editor opens it where the
     * body does not name it for stock (xt3_stock_list). */
    if (child->kind != XT3_MENU_PAGE_KIND_ALT && child->rows && child->resources && (int)child->rows[0].key != ROW_END &&
        !child->resources[0].words[XT3_MENU_CAPTION_WORD] &&
        !child->resources[0].words[XT3_MENU_GROUP_CAPTION_WORD])
        return xt3_stock_row(key, path, depth, row, route);
    if (child->rows || child->kind != 0) return 0;
    return xt3_stock_row(key, path, depth, row, route);
}

int Focalized_xt3MenuPagePicker(unsigned int tab, const unsigned char *path, unsigned int depth,
                                unsigned int row)
{
    return Focalized_xppMenuPagePicker(&xt3_menu_model, tab, path, depth, row);
}

int Focalized_xt3MenuValueEditor(unsigned int tab, const unsigned char *path, unsigned int depth,
                                 unsigned int row)
{
    return Focalized_xppMenuValueEditor(&xt3_menu_model, tab, path, depth, row);
}

int Focalized_xt3MenuChoices(unsigned int tab, const unsigned char *path, unsigned int depth,
                             unsigned int row, struct Focalized_XppChoices *out)
{
    return Focalized_xppMenuChoices(&xt3_menu_model, tab, path, depth, row, out);
}

int Focalized_xt3HiddenChoices(unsigned int property, struct Focalized_XppChoices *out)
{
    return Focalized_xppHiddenChoices(&xt3_menu_model, property, out);
}

int Focalized_xt3MenuChoiceText(const struct Focalized_XppChoice *choice, char *out,
                                unsigned int capacity)
{
    return Focalized_xppMenuChoiceText(&xt3_menu_model, choice, out, capacity);
}

/* 1 when both texts hold the same letters and digits, whatever their spacing, case and icon glyphs. */
static int same_words(const char *a, const char *b)
{
    for (;;) {
        while (*a && !((*a >= '0' && *a <= '9') || (*a >= 'A' && *a <= 'Z') || (*a >= 'a' && *a <= 'z'))) ++a;
        while (*b && !((*b >= '0' && *b <= '9') || (*b >= 'A' && *b <= 'Z') || (*b >= 'a' && *b <= 'z'))) ++b;
        if (!*a || !*b) return !*a && !*b;
        if ((*a | 0x20) != (*b | 0x20)) return 0;
        ++a;
        ++b;
    }
}

/* A value's description is a message of up to XT3_COUNTED_LINES lines, each its own
 * uilib_text_resolve(id, line) answer, joined by '\n'. Past the description the message repeats
 * the value's own caption (FILM SIMULATION's), which ends the description. The message's own count of
 * lines ends it where the body locates uilib_text_lines: the X-S10's movie TRACKING SENSITIVITY and AF SPEED
 * descriptions have two lines, and a third read drew the first line of the other's as theirs. */
int Focalized_xt3MenuChoiceDescription(const struct Focalized_XppChoice *choice, char *out,
                                       unsigned int capacity)
{
    unsigned int line, lines, used = 0;
    char caption[XT3_DESCRIPTION_LINE_BYTES];
    /* Mod text (an added film's description) has lines as a message has, but only the reader's count
     * ends it: without one it is read as one line. */
    const int mod_text = choice->description > XT3_DYNAMIC_ID && choice->description < XT3_ICON_ID;
    if (!choice->description ||
        (choice->description >= XT3_MESSAGE_ID_END && !(mod_text && uilib_text_lines)))
        return Focalized_xppMenuChoiceDescription(&xt3_menu_model, choice, out, capacity);
    out[0] = 0;
    /* 0 for an id the reader does not count (or no reader): the read is as before then. */
    lines = uilib_text_lines ? (unsigned int)uilib_text_lines(choice->description) : 0;
    for (line = 0; line < (lines ? XT3_COUNTED_LINES : XT3_DESCRIPTION_LINES); ++line) {
        char text[XT3_DESCRIPTION_LINE_BYTES];
        unsigned int length;
        if (line && line == lines) break;
        if (!Focal_StockText_decode(uilib_text_resolve(choice->description, line), text, sizeof text, 0))
            break;
        if (Focalized_xt3MenuChoiceText(choice, caption, sizeof caption) && same_words(text, caption)) break;
        length = (unsigned int)strlen(text);
        if (used + (line ? 1u : 0u) + length + 1u > capacity) break;
        if (line) out[used++] = '\n';
        memcpy(out + used, text, length + 1u);
        used += length;
    }
    return used != 0;
}

unsigned int Focalized_xt3MenuListValueRowResource(unsigned int tab, const unsigned char *path,
                                                   unsigned int depth, unsigned int row)
{
    return Focalized_xppMenuListValueWord(&xt3_menu_model, tab, path, depth, row, XT3_MENU_ROW_WORD);
}

/* The CUSTOM slot settings: SELECT CUSTOM SETTING (45) and EDIT/SAVE CUSTOM SETTING (46). Stock
 * shows each slot's stored film simulation as the badge of its row: the stored film is the byte
 * of the film setting that backup_get reads for the slot's profile (the profile stock's save and
 * recall copy, conv_lookup(the slot setting, slot, 0, 1)), and its badge is that film's value record word. The
 * byte is the backup's code, not the menu key: stock's live read converts it with
 * conv_lookup(film, stored, 1, 0) (CLASSIC CHROME is stored 13, key 14; ETERNA stored 18, key 15). */
enum { XT3_CUSTOM_SELECT_PROPERTY = FOCAL_XP4_PROPERTY_CUSTOM_SELECT,
       XT3_CUSTOM_EDIT_PROPERTY = FOCAL_XP4_PROPERTY_CUSTOM_EDIT,
       XT3_STORED_FILM_PROPERTY = FOCAL_XP4_PROPERTY_FILM,
       XT3_CUSTOM_SLOTS = 7 };
#ifdef XPP_BACKUP_GET_COPY_ARGUMENT
/* The body's backup_get takes a fifth argument, the copy C1..C4 are read from (AUTO UPDATE SETTING keeps two);
 * stock's four-argument entry passes the one in use. */
#define backup_get backup_get_by_profile
#endif
extern unsigned int backup_get(unsigned int property, unsigned int bank, unsigned int stored,
                               unsigned int profile);

/* The row word of film `value`, a custom setting's. A film with a filter is a row of the list its film's row
 * opens (X-T3: key 16 opens 17 ACROS, 18 R, 19 Ye, 20 G), and stock's (property, key) search answers those keys
 * with PROVIA's word, so the group is asked first. */
static unsigned int xt3_film_row_resource(unsigned int tab, unsigned int key, unsigned int value)
{
    unsigned int resource = Focalized_xppMenuTabGroupWord(&xt3_menu_model, tab, XT3_STORED_FILM_PROPERTY, value,
                                                          XT3_MENU_ROW_WORD);
    return resource ? resource : menu_value_resource(key, XT3_STORED_FILM_PROPERTY, value, XT3_MENU_ROW_WORD);
}

unsigned int Focalized_xt3MenuValueRowResource(unsigned int tab, unsigned int property)
{
    unsigned int key = xt3_tab_key(tab), value;
    if (!key || xpp_menu_property_values(property)) return 0; /* a mod's row keeps its label */
    /* ACROS and MONOCHROME with their filters, still and movie: rows of the lists the film's row opens. */
    value = Focalized_xppMenuTabGroupWord(&xt3_menu_model, tab, property, Focalized_xppShownKey(property),
                                          XT3_MENU_ROW_WORD);
    if (value) return value;
    /* The key the row's caption is read for. ISO at an AUTO profile holds a code that is no key of its list,
     * and the value records caption that code as another row: the row drew H (51200) for AUTO3 on the
     * X-S10 3.11 while its picker and stock's own row read AUTO3. */
    value = Focalized_xppMenuTabShownKey(&xt3_menu_model, tab, property);
    return menu_value_resource(key, property, value, XT3_MENU_ROW_WORD);
}

static unsigned int xt3_custom_film_resource(unsigned int tab, unsigned int key, unsigned int slot)
{
    unsigned int profile;
    if (slot >= XT3_CUSTOM_SLOTS) return 0;
    profile = conv_lookup(XT3_CUSTOM_SELECT_PROPERTY, slot, 0, 1) & 0xff;
    if (profile >= XT3_CUSTOM_SLOTS) return 0;
    return xt3_film_row_resource(tab, key, conv_lookup(XT3_STORED_FILM_PROPERTY,
                                                       backup_get(XT3_STORED_FILM_PROPERTY, 0, 0, profile) & 0xff,
                                                       1, 0));
}

/* The badge of a row of the EDIT/SAVE CUSTOM SETTING page `path`/`depth` names; 0 for any other row. */
unsigned int Focalized_xt3MenuCustomRowResource(unsigned int tab, const unsigned char *path,
                                                unsigned int depth, unsigned int row)
{
    unsigned int key = xt3_tab_key(tab), level, at;
    const struct menu_table *table = key ? menu_table_by_key(key) : 0;
    for (level = 0; table && level < depth; ++level) {
        at = table->rows ? Focalized_xppRawRow(&xt3_menu_model, table, path[level]) : UINT_MAX;
        if (at == UINT_MAX) return 0;
        table = Focalized_xppRowChild(table, at);
    }
    if (!table || !depth || !table->rows ||
        (table->property != XT3_CUSTOM_EDIT_PROPERTY && table->property != XT3_CUSTOM_SELECT_PROPERTY))
        return 0;
    at = Focalized_xppRawRow(&xt3_menu_model, table, row);
    if (at == UINT_MAX) return 0;
    return xt3_custom_film_resource(tab, key, (unsigned int)table->rows[at].key);
}

/* The badge stock draws at the right of a choice: the stored film simulation of a CUSTOM slot's. */
unsigned int Focalized_xt3MenuChoiceRowResource(unsigned int tab, const struct Focalized_XppChoice *choice)
{
    unsigned int key = xt3_tab_key(tab);
    if (key && (choice->property == XT3_CUSTOM_SELECT_PROPERTY ||
                choice->property == XT3_CUSTOM_EDIT_PROPERTY))
        return xt3_custom_film_resource(tab, key, choice->key);
    /* Stock draws no badge at the right of any other popup choice. */
    return 0;
}

/* The settings whose value stock's row-value reader (UILIB 0x340835c) draws only while the flash
 * unit state (the byte FOCAL_XP4_FLASH_UNIT_STATE of the record that pointer flash_unit_record
 * holds: +0x24 on the X-T3; the X-S10's reader 0x3943230 takes +0x28) has reached `state`: COMMANDER SETTING and CH SETTING from 3, LED LIGHT SETTING from 2. Below it the reader
 * answers no value; its other settings go through the item rule menu_value_hidden. */
static const struct { unsigned short property; unsigned char state; } xt3_flash_unit_values[] = {
    {FOCAL_XP4_PROPERTY_COMMANDER, 3}, {FOCAL_XP4_PROPERTY_FLASH_CHANNEL, 3}, {FOCAL_XP4_PROPERTY_LED_LIGHT, 2},
};
enum { XT3_FLASH_UNIT_STATE = FOCAL_XP4_FLASH_UNIT_STATE, XT3_FLASH_TAB_KEY = FOCALIZED_XT3_KEY_FLASH };

/* 1 when stock's row-value readers draw no value for the setting: a flash setting while no flash
 * unit is in use, or any setting whose item rule hides the value. */
int Focalized_xt3MenuValueHidden(unsigned int tab, unsigned int property)
{
    unsigned int key = xt3_tab_key(tab), i;
    if (!key || xpp_menu_property_values(property)) return 0;
    for (i = 0; i < sizeof xt3_flash_unit_values / sizeof xt3_flash_unit_values[0]; ++i)
        if (xt3_flash_unit_values[i].property == property)
            return !flash_unit_record ||
                   flash_unit_record[XT3_FLASH_UNIT_STATE] < xt3_flash_unit_values[i].state;
    /* The item rule answers nonzero for settings whose values stock draws all the same (H.264,
     * SHUTTER TYPE, FACE/EYE DETECTION and others of the MOVIE, AF/MF and SHOOTING tabs): it only
     * blanks the value in the FLASH tab. */
    return key == XT3_FLASH_TAB_KEY && menu_value_hidden(key, property, Focalized_xppShownKey(property)) != 0;
}

int Focalized_xt3MenuStockRuns(unsigned int property)
{
    return xt3_stock_list(property);
}

extern unsigned int setp_effective_get(unsigned int property);

enum { XT3_MOVIE_MODE_PROPERTY = FOCAL_XP4_PROPERTY_MOVIE_MODE, XT3_MOVIE_MODE_KEY = FOCAL_XP4_MOVIE_MODE_KEY,
       XT3_MOVIE_SIZE_PROPERTY = FOCAL_XP4_PROPERTY_MOVIE_SIZE, XT3_MOVIE_RATE_PROPERTY = FOCAL_XP4_PROPERTY_MOVIE_RATE };

int Focalized_xt3MenuMovieModeIcons(unsigned int property, unsigned int icons[2])
{
    if (property != XT3_MOVIE_MODE_PROPERTY) return 0;
    icons[0] = menu_value_resource(XT3_MOVIE_MODE_KEY, XT3_MOVIE_SIZE_PROPERTY,
                                   setp_effective_get(XT3_MOVIE_SIZE_PROPERTY), XT3_MENU_ROW_WORD);
    icons[1] = menu_value_resource(XT3_MOVIE_MODE_KEY, XT3_MOVIE_RATE_PROPERTY,
                                   setp_effective_get(XT3_MOVIE_RATE_PROPERTY), XT3_MENU_ROW_WORD);
    return 1;
}

/* SAVE CURRENT SETTINGS in the Focal page keeps the current settings.
 * The native edit-save tail is reserved for stock's own edit snapshot. */
enum { XT3_CUSTOM_SAVE_PROPERTY = FOCAL_XP4_PROPERTY_CUSTOM_SAVE };

/* The slot of the CUSTOM n page whose first row (stock's leaf key 0, SAVE CURRENT SETTINGS) is
 * `row`; -1 for any other row. */
static int custom_current_row_slot(unsigned int tab, const unsigned char *path, unsigned int depth,
                                   unsigned int row)
{
    const struct menu_table *table = menu_table_by_key(xt3_tab_key(tab)), *parent = 0;
    unsigned int level, at = UINT_MAX, own;
    for (level = 0; table && level < depth; ++level) {
        at = table->rows ? Focalized_xppRawRow(&xt3_menu_model, table, path[level]) : UINT_MAX;
        if (at == UINT_MAX) return -1;
        parent = table;
        table = Focalized_xppRowChild(table, at);
    }
    if (!table || !parent || table->property != XT3_CUSTOM_SAVE_PROPERTY || !table->rows) return -1;
    own = Focalized_xppRawRow(&xt3_menu_model, table, row);
    if (own == UINT_MAX || (unsigned int)table->rows[own].key != 0 || table->rows[own].child) return -1;
    return (int)parent->rows[at].key;
}

/* SAVE CURRENT SETTINGS on a CUSTOM n page, as stock's: the camera's current settings go into the
 * slot, then the caller leaves the page (its SET OK? would write the page's old values over it). */
int Focalized_xt3MenuSaveCustom(unsigned int tab, const unsigned char *path, unsigned int depth,
                                unsigned int row)
{
    const int slot = custom_current_row_slot(tab, path, depth, row);
    if (slot < 0) return 0;
    Focalized_xt3CustomSaveCurrent((unsigned int)slot);
    /* This result means the row was handled. A storage failure must not
     * fall through to a second write through stock's edit-save command. */
    return 1;
}

/* RESET on a CUSTOM n page (stock's leaf row key 15 of EDIT/SAVE CUSTOM SETTING's slot page). */
enum { XT3_CUSTOM_RESET_ROW_KEY = 15 };
int Focalized_xt3MenuCustomResetRow(unsigned int tab, const unsigned char *path, unsigned int depth,
                                    unsigned int row)
{
    const struct menu_table *table = menu_table_by_key(xt3_tab_key(tab));
    unsigned int level, at;
    for (level = 0; table && level < depth; ++level) {
        at = table->rows ? Focalized_xppRawRow(&xt3_menu_model, table, path[level]) : UINT_MAX;
        if (at == UINT_MAX) return 0;
        table = Focalized_xppRowChild(table, at);
    }
    if (!table || table->property != XT3_CUSTOM_SAVE_PROPERTY || !table->rows) return 0;
    at = Focalized_xppRawRow(&xt3_menu_model, table, row);
    return at != UINT_MAX && (unsigned int)table->rows[at].key == XT3_CUSTOM_RESET_ROW_KEY &&
           !table->rows[at].child;
}

int Focalized_xt3MenuCustomEditSlot(unsigned int tab, const unsigned char *path, unsigned int depth,
                                    unsigned int row)
{
    const struct menu_table *table = menu_table_by_key(xt3_tab_key(tab));
    unsigned int level, at;
    for (level = 0; table && level < depth; ++level) {
        at = table->rows ? Focalized_xppRawRow(&xt3_menu_model, table, path[level]) : UINT_MAX;
        if (at == UINT_MAX) return -1;
        table = Focalized_xppRowChild(table, at);
    }
    if (!table || table->property != XT3_CUSTOM_EDIT_PROPERTY || !table->rows) return -1;
    at = Focalized_xppRawRow(&xt3_menu_model, table, row);
    if (at == UINT_MAX || !table->rows[at].child || (unsigned int)table->rows[at].key >= XT3_CUSTOM_SLOTS)
        return -1;
    return (int)table->rows[at].key;
}
