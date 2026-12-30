#ifndef XPP_FOCAL_MENU_H
#define XPP_FOCAL_MENU_H

#include "fm_xpp_menu_rows.h"

struct menu_resource;

enum FM_XppStockChild {
    FM_XPP_CHILD_NONE,
    FM_XPP_CHILD_SECTION,
    FM_XPP_CHILD_VALUES,
    FM_XPP_CHILD_AXIS,
    FM_XPP_CHILD_STOCK_VALUES,
};

struct FM_XppStockTab {
    unsigned short key;
    unsigned char accent;
    unsigned char divider;
    unsigned char page_artwork;
};

/* Table layout and resource roles come from the selected firmware. */
struct FM_XppStockMenu {
    const struct FM_XppStockTab *tabs;
    unsigned int tab_count, my_tab, my_title, my_empty_key; /* my_tab >= tab_count when absent */
    const struct menu_table *my_settings_table;
    unsigned int message_limit, direct_text_limit;
    unsigned int title_word, caption_word, value_word, option_word, strip_art_word;
    unsigned int max_rows, fn_rows, option_rows, rows_per_page;
    unsigned int section_property, axis_min_rows, value_max_width;
    unsigned int blocked_header_offset, blocked_header_mask;
    unsigned int reset_table, checklist_table, custom_picker_table, preview_parent;
    /* The setting whose value pairs a picture with "lines/rate" (MOVIE MODE),
     * or 0: its rows show the picture and the rate. */
    unsigned int picture_rate_property;
    const unsigned short *stock_screens;
    unsigned int stock_screen_count;
};

/* Body UI services and exceptions around the table reader. */
struct FM_XppStockMenuHost {
    struct menu_table *(*my_table)(void);
    const struct menu_table *my_merged_table;
    unsigned int (*my_count)(void);
    int (*stock_text)(unsigned int resource, char *out, unsigned int capacity);
    int (*value_text)(unsigned int resource, char *out, unsigned int capacity);
    int (*value_override)(const struct menu_table *child, unsigned int value,
                          struct Focal_Row *out);
    unsigned int (*value_artwork_fallback)(const struct menu_table *child, unsigned int row);
    int (*plain_choice_table)(const struct menu_table *table);
    unsigned int (*checkmark)(void);
    int (*row_custom)(const struct menu_table *table, unsigned int raw);
    unsigned int (*choice_property)(const struct menu_table *parent,
                                    const struct menu_table *child, unsigned int raw);
    int (*choice_open)(const struct menu_table *table, unsigned int property, unsigned int *current);
    unsigned int (*choice_key)(unsigned int option);
    unsigned int (*choice_count)(void);
    int (*choice_row)(unsigned int option, struct Focal_Row *out);
    int (*choice_apply)(unsigned int option);
    /* A body whose value lists stock previews while its cursor moves stages
     * `key` on the open list, and puts the value the list opened with back for
     * FM_ACTION_NONE (BACK). Its presence makes those lists (the child kind
     * FM_XPP_CHILD_STOCK_VALUES) choice rows of the shared picker instead of
     * rows handed to stock's own screen. */
    int (*choice_preview)(unsigned int key);
    /* Rows whose child is a scale (one step per row): the body runs them as
     * the shared slider, so the row's action is a range. 0 leaves the row to
     * the body's own scale screen (stock's live display adjustment). */
    int (*choice_range)(const struct menu_table *table, unsigned int raw);
    /* The list choice_open opened is such a scale. */
    int (*choice_is_range)(void);
    /* A body whose rows open its own live picker over the live image (a wheel
     * of the value's options): the row's options are the body's list, not a
     * stock child table. The tree routes the row and MenuLivePicker draws it;
     * the picker's action asks the body for the options and stages or applies
     * them. */
    int (*live_row)(FM_MenuId row);
    /* Open the row's picker, or confirm it is open: 1 when open, `current` is
     * the option it holds. */
    int (*live_open)(FM_MenuId row, unsigned int *current);
    /* Leave it: put back anything staged and stop showing it. */
    void (*live_close)(void);
    unsigned int (*live_count)(void);
    unsigned int (*live_key)(unsigned int option);
    int (*live_option)(unsigned int option, struct Focal_Row *out);
    /* Show the option with `key` on the live image, or the one it opened with
     * for FM_ACTION_NONE; 1 when taken. */
    int (*live_preview)(unsigned int key);
    /* Make the option with `key` the value; 1 when applied. */
    int (*live_apply)(unsigned int key);
};

struct FM_XppStockTabState {
    unsigned char *status;
    unsigned short *visible_to_raw;
    unsigned int tab, rows, visible;
};

extern struct FM_XppStockTabState fm_xpp_stock_tab_state;
extern const struct FM_XppStockMenu fm_xpp_stock_menu;
extern const struct FM_XppStockMenuHost fm_xpp_stock_menu_host;

struct menu_table *FM_XppStock_tabTable(unsigned int tab);
unsigned int FM_XppStock_rawRows(const struct menu_table *table);
int FM_XppStock_slotUsed(int my, const struct menu_table *table, unsigned int row);
void FM_XppStock_invalidateTabs(void);
int FM_XppMenu_myEmpty(unsigned int tab);
unsigned int FM_XppMenu_mySetting(const struct menu_table **section, unsigned int *raw);
unsigned int FM_XppStock_tabRawCount(unsigned int tab);
unsigned int FM_XppStock_tabRawIndex(unsigned int tab, unsigned int visible);
unsigned int FM_XppStock_tabVisibleIndex(unsigned int tab, unsigned int raw);
int FM_XppStock_visibleRow(unsigned int tab, unsigned int visible, struct Focal_Row *out);
unsigned int FM_XppStock_tabPageSize(unsigned int tab);
int FM_XppStock_stockScreen(unsigned int id);
unsigned int FM_XppStock_tableRows(const struct menu_table *table);
unsigned int FM_XppStock_rowLabelWord(const struct menu_table *table);
int FM_XppStock_rowText(unsigned int resource, char *text);
unsigned int FM_XppStock_captionGlyph(const char *text);
unsigned int FM_XppStock_choiceArtwork(const struct menu_resource *record);
int FM_XppStock_choiceCaption(const struct menu_resource *record, char *text);
enum FM_XppStockChild FM_XppStock_childKind(const struct menu_table *table, unsigned int id);
unsigned int FM_XppStock_valueResource(const struct menu_table *table, unsigned int value,
                                      unsigned int field);
unsigned int FM_XppStock_childTitle(const struct menu_table *table);
/* The caption a slider for a row of `table` takes when `table` is a value
 * list: the setting's own caption, the row of the page that opened the list
 * (EVF BRIGHTNESS for the MANUAL row's scale), as the X70 titles its sliders
 * with the setting's name. `*owner` and `*raw` name that row (its icon joins
 * the title). 0 when `table` is a page, so the row's own caption names the
 * slider. */
unsigned int FM_XppStock_listTitle(const struct menu_table *table,
                                   const struct menu_table **owner,
                                   unsigned int *raw);
/* The caption resource a row of `table` shows (a tab row through stock's own
 * lookup, any other table's record). */
unsigned int FM_XppStock_rowCaptionResource(const struct menu_table *table,
                                            unsigned int raw);
void FM_XppStock_setValueText(struct Focal_Row *out, const char *text);
const char *FM_XppStock_choiceLabel(const struct menu_table *table, unsigned int raw, char *text);
unsigned int FM_XppStock_settingKey(unsigned int property);
/* The byte that tells stock which row's setting a shared property means, or 0.
 * `request` is the property to ask stock for and `slot` what the byte holds
 * for this setting. LARGE INDICATORS DISP. SETTING's L1 to R4 share one. */
volatile unsigned char *FM_XppStock_sharedSlot(unsigned int property, unsigned int *request,
                                               unsigned char *slot);
void FM_XppStock_rowValue(unsigned int parent, const struct menu_table *child,
                         unsigned int property, struct Focal_Row *out);
int FM_XppStock_tabRow(const struct menu_table *table, unsigned int tab,
                      unsigned int raw, struct Focal_Row *out);

unsigned int FM_XppStock_tabStaticRaw(unsigned int tab, unsigned int row);

unsigned int FM_XppStock_tabUsedRows(unsigned int tab);

int FM_XppStock_tabOfListRow(const void *list, unsigned int row);

/* The setting of a validated raw row. */
unsigned int FM_XppStock_setting(const struct menu_table *table, unsigned int raw);

#endif
