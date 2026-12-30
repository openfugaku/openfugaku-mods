/* The stock REC menu as Focal rows (xt3_menu_model.c). Tab n is the n-th tab the stock
 * menu shows over REC (Focalized_xt3MenuTabKey names its table); its rows are the stock rows, a row that opens a group of rows (the SET UP
 * sections) reports `opens` and no value. The bodies that compile this header (X-T3, X-T4,
 * X-E4 and X-S10 X-Processor 4 bodies) keep one contract; only the table keys, the menu table kinds and the
 * setting properties a body names differ, and each body's target names them (FOCAL_XP4_*). */
#ifndef FOCAL_XT3_MENU_MODEL_H
#define FOCAL_XT3_MENU_MODEL_H

#include "focal_components.h"
#include "focal_xpp_menu_model.h"

/* The stock tab tables, by table key: the tabs are the REC tab table's available rows, so a
 * tab's index is its place among those, and its key says which it is. The keys and the tab count
 * are each body's facts (FOCAL_XP4_TAB_* in its target header or defines). */
enum Focalized_Xt3MenuTabKey {
    FOCALIZED_XT3_KEY_IMAGE_QUALITY = FOCAL_XP4_TAB_IMAGE_QUALITY,
    FOCALIZED_XT3_KEY_AF_MF = FOCAL_XP4_TAB_AF_MF,
    FOCALIZED_XT3_KEY_SHOOTING = FOCAL_XP4_TAB_SHOOTING,
    FOCALIZED_XT3_KEY_FLASH = FOCAL_XP4_TAB_FLASH,
    FOCALIZED_XT3_KEY_MOVIE = FOCAL_XP4_TAB_MOVIE,
    FOCALIZED_XT3_KEY_SET_UP = FOCAL_XP4_TAB_SET_UP,
    FOCALIZED_XT3_KEY_MY_MENU = FOCAL_XP4_TAB_MY_MENU,
    FOCALIZED_XT3_TABS = FOCAL_XP4_TABS,
};

/* The tabs the stock menu shows over REC, read again on each call (MY MENU appears with its
 * first item). */
unsigned int Focalized_xt3MenuTabCount(void);
unsigned int Focalized_xt3MenuTabKey(unsigned int tab);
unsigned int Focalized_xt3MenuRowCount(unsigned int tab);
int Focalized_xt3MenuTabTitle(unsigned int tab, char *out, unsigned int capacity);
/* 1 when filled, 0 past the end or when stock has no caption for the row. */
int Focalized_xt3MenuRow(unsigned int tab, unsigned int row, struct Focal_Row *out);
/* The setting property row `row` of `tab` opens, or 0 for a group of rows. */
unsigned int Focalized_xt3MenuRowProperty(unsigned int tab, unsigned int row);

/* The list a row path opens (see Focalized_xppMenuListRow): depth 0 is the tab's own rows. */
unsigned int Focalized_xt3MenuListCount(unsigned int tab, const unsigned char *path,
                                        unsigned int depth);
int Focalized_xt3MenuListRow(unsigned int tab, const unsigned char *path, unsigned int depth,
                             unsigned int row, struct Focal_Row *out);
unsigned int Focalized_xt3MenuListProperty(unsigned int tab, const unsigned char *path,
                                           unsigned int depth, unsigned int row);
unsigned int Focalized_xt3MenuListValueProperty(unsigned int tab, const unsigned char *path,
                                               unsigned int depth, unsigned int row);

/* 1 when the row is a check box (Focalized_xppMenuToggle), naming its property and state. */
int Focalized_xt3MenuToggle(unsigned int tab, const unsigned char *path, unsigned int depth,
                            unsigned int row, unsigned int *property, unsigned int *checked);
/* MENU/OK on the check box row: its other key is applied (Focalized_xppMenuToggleApply). 1 when applied. */
int Focalized_xt3MenuToggleApply(unsigned int tab, const unsigned char *path, unsigned int depth,
                                 unsigned int row);
/* 1 when the list `path` names is a check-box list whose DISP/BACK puts back the boxes changed since it opened
 * (a target's FOCAL_XT3_MENU_CHECK_BOX_UNDO_LISTS). */
int Focalized_xt3MenuBoxesUndo(unsigned int tab, const unsigned char *path, unsigned int depth);

/* 1 when the row opens a group of fields edited together (MOUNT ADAPTOR's focal length digits);
 * the field values' text. */
int Focalized_xt3MenuFieldGroup(unsigned int tab, const unsigned char *path, unsigned int depth,
                                unsigned int row, struct Focalized_XppFields *out);
/* 1 when the table the row opens holds only fields, a field group or a table stock draws itself. */
int Focalized_xt3MenuRowFields(unsigned int tab, const unsigned char *path, unsigned int depth,
                               unsigned int row, struct Focalized_XppFields *out);
/* The focal length in millimetres of the lens in use when `property` is the body's MOUNT ADAPTOR SETTING
 * list (a target's FOCAL_XT3_MOUNT_ADAPTOR_PROPERTY), else 0. */
unsigned int Focalized_xt3MenuMountFocalLength(unsigned int property);
int Focalized_xt3FieldText(const struct Focalized_XppField *field, unsigned int rank, char *out,
                           unsigned int capacity);
unsigned int Focalized_xt3FieldResource(const struct Focalized_XppField *field, unsigned int rank);
/* What stock's list writes beside the row of GRAIN EFFECT's ROUGHNESS and SIZE (X-S10 3.11, X-T4 2.12, X-E4 2.01):
 * the badge of the two values in use, or the word of ROUGHNESS when it is OFF. 0 for any other group. */
unsigned int Focalized_xt3MenuGrainResource(const struct Focalized_XppFields *fields);
/* How stock's own menu reaches a row: level 0 is the REC tab table (the tab rail) and the row
 * of the row's tab, each further level a table on the way down and the row its cursor takes,
 * the last level the table that holds the row and the row itself. Tables are stock's table
 * headers (struct menu_table), rows their keys. */
#define FOCALIZED_XT3_STOCK_ROUTE_LEVELS (FOCALIZED_XPP_MENU_DEPTH + 2u)
struct Focalized_Xt3StockRoute {
    unsigned int count;
    const void *table[FOCALIZED_XT3_STOCK_ROUTE_LEVELS];
    unsigned int row[FOCALIZED_XT3_STOCK_ROUTE_LEVELS];
    /* The OK on the row runs a command or opens stock's question before it (FORMAT): no key of the walk is
     * typed twice (xt3_stock_handoff.c). */
    unsigned int command;
};
/* 1 when row `row` of the list `path` names below the tab is an action or screen stock runs
 * itself, filling `route` (when not null) with the way stock's menu reaches it. */
int Focalized_xt3MenuCustomResetRow(unsigned int tab, const unsigned char *path, unsigned int depth,
                                    unsigned int row);
void Focalized_xt3MenuCustomReset(void);
/* The lib/menu item whose row this is, or 0 for a stock row. */
struct xpp_menu_item;
const struct xpp_menu_item *Focalized_xt3MenuRowItem(unsigned int tab, const unsigned char *path,
                                                     unsigned int depth, unsigned int row);
/* The page behind a mod's row opens: its rows are counted again, as stock's menu does when it opens one. */
void Focalized_xt3MenuPageOpens(unsigned int tab, const unsigned char *path, unsigned int depth, unsigned int row);
int Focalized_xt3MenuModCommand(unsigned int tab, const unsigned char *path, unsigned int depth,
                                unsigned int row);
int Focalized_xt3MenuStockAction(unsigned int tab, const unsigned char *path, unsigned int depth,
                                 unsigned int row, struct Focalized_Xt3StockRoute *route);
/* A row of a list whose cursor row is the setting (a target's FOCAL_XT3_MENU_ROW_CHOICE_LISTS: FACE/EYE
 * DETECTION SETTING, MF ASSIST, EVF BRIGHTNESS on the X-S10 3.11): the list's table index and setting, the
 * row's key, whether the list holds the row, and whether the row opens a second list of its own. */
struct Focalized_Xt3RowChoice {
    unsigned int table, property, key;
    unsigned char held, opens;
};
/* 1 when row `row` of the list `path` names below the tab is such a row, filling `out`. */
int Focalized_xt3MenuRowChoice(unsigned int tab, const unsigned char *path, unsigned int depth,
                               unsigned int row, struct Focalized_Xt3RowChoice *out);
/* 1 when the row's row word is no value of the row, as stock's row-value reader has it: the row its list holds
 * opens a table of its own and the body does not name the list's setting (FOCAL_XT3_MENU_HELD_PAGE_VALUES). */
int Focalized_xt3MenuHeldRowPage(unsigned int tab, const unsigned char *path, unsigned int depth, unsigned int row);
/* The row word stock's row draws as the value of the row that opens such a list while the held row opens a
 * second list: that list's held value. Likewise for a list a target names in FOCAL_XT3_MENU_SECOND_LIST_VALUES
 * (MULTI EXPOSURE on the X-T4 2.12), whose held row has a word of its own, unless the
 * row is disabled. 0 otherwise. */
unsigned int Focalized_xt3MenuRowChoiceResource(unsigned int tab, const unsigned char *path, unsigned int depth,
                                                unsigned int row);
/* 1 when the row opens a picker whose chosen value then opens that value's page of settings
 * (ISO AUTO SETTING). */
int Focalized_xt3MenuPagePicker(unsigned int tab, const unsigned char *path, unsigned int depth,
                                unsigned int row);
/* 1 when the row opens DATE/TIME, which the screen draws as an editor of its own. */
int Focalized_xt3MenuValueEditor(unsigned int tab, const unsigned char *path, unsigned int depth,
                                 unsigned int row);
/* The row word of the current value of the setting row `row` of a nested list opens, read from the
 * setting's own table (stock's search does not reach a setting inside a page of a page). */
unsigned int Focalized_xt3MenuListValueRowResource(unsigned int tab, const unsigned char *path,
                                                   unsigned int depth, unsigned int row);
/* The choices of an enumerated setting row (Focalized_xppMenuChoices) with their captions. */
int Focalized_xt3MenuChoices(unsigned int tab, const unsigned char *path, unsigned int depth,
                             unsigned int row, struct Focalized_XppChoices *out);
/* The choices of a setting whose stock row a mod hides (Focalized_xppHiddenChoices). */
int Focalized_xt3HiddenChoices(unsigned int property, struct Focalized_XppChoices *out);
int Focalized_xt3MenuChoiceText(const struct Focalized_XppChoice *choice, char *out,
                                unsigned int capacity);
/* The description of a choice, as the stock picker shows it with the focused value; 0 for none. */
int Focalized_xt3MenuChoiceDescription(const struct Focalized_XppChoice *choice, char *out,
                                       unsigned int capacity);

/* The resource word stock's menu rows draw for the current value of the setting `property` of
 * tab `tab`: a stock icon id (0xff......, a GVFF badge) or a text id (see
 * Focalized_xt3ResourceText); 0 when the value has none. */
unsigned int Focalized_xt3MenuValueRowResource(unsigned int tab, unsigned int property);

/* The film badge stock draws at the right of a row of the EDIT/SAVE CUSTOM SETTING page: the film
 * simulation stored in that slot; 0 for any other row. */
unsigned int Focalized_xt3MenuCustomRowResource(unsigned int tab, const unsigned char *path,
                                                unsigned int depth, unsigned int row);

/* The row word of one choice's value record: the badge stock draws at that choice's right. */
unsigned int Focalized_xt3MenuChoiceRowResource(unsigned int tab, const struct Focalized_XppChoice *choice);

/* 1 when stock draws no value for the setting `property` of tab `tab` (its item rule hides it). */
int Focalized_xt3MenuValueHidden(unsigned int tab, unsigned int property);
/* 1 for a list stock runs itself (FOCAL_XT3_MENU_STOCK_LISTS). Its row shows a value only where the value's record has
 * a row word: RESET's four commands have none, and stock's row is empty. */
int Focalized_xt3MenuStockRuns(unsigned int property);

/* MOVIE MODE (a composite of the movie size and frame rate settings) draws two icons in stock:
 * 1 and their icon ids when `property` is MOVIE MODE, else 0. */
int Focalized_xt3MenuMovieModeIcons(unsigned int property, unsigned int icons[2]);

/* OK on a leaf row: 1 when it is a CUSTOM slot page's SAVE CURRENT SETTINGS and stock's save ran. */
/* Stock's custom setting page, as stock runs it: the slot of the CUSTOM row `row` of the EDIT/SAVE
 * CUSTOM SETTING page path/depth names (-1 for any other row); opening a slot loads it into the
 * current settings over a snapshot, closing saves it (save) or restores the snapshot. */
int Focalized_xt3MenuCustomEditSlot(unsigned int tab, const unsigned char *path, unsigned int depth,
                                    unsigned int row);
int Focalized_xt3MenuCustomEditOpen(unsigned int slot);
void Focalized_xt3MenuCustomEditClose(int save);
/* The name a custom setting holds (EDIT CUSTOM NAME); 0 when it has none. */
int Focalized_xt3MenuCustomName(unsigned int slot, char *text, unsigned int capacity);
void Focalized_xt3MenuCustomLoadCurrent(void);
/* SAVE CURRENT SETTINGS: the camera's current settings into custom slot `slot`, as the body's stock
 * save does it (custom_save_slots.c or custom_save_profile_copy.c, chosen per body by lib.json). */
void Focalized_xt3CustomSaveCurrent(unsigned int slot);
int Focalized_xt3MenuSaveCustom(unsigned int tab, const unsigned char *path, unsigned int depth,
                                unsigned int row);

/* The text of a stock resource word as UTF-8; 1 when written. */
int Focalized_xt3ResourceText(unsigned int resource, char *out, unsigned int capacity);
/* The same, with stock's narrow glyphs for ASCII (U+E100 + the character: the digits of DR100%)
 * read as that ASCII; stock's pictograms (U+F000..) are kept. */
int Focalized_xt3ResourceAsciiText(unsigned int resource, char *out, unsigned int capacity);

/* The text of a stock string: a number (" 0", "+1.5") or the "__DUMMY__" placeholder name of the
 * Fn list's dummy row; 1 when written. */
int Focalized_xt3StockStringText(const char *text, char *out, unsigned int capacity);
#endif
