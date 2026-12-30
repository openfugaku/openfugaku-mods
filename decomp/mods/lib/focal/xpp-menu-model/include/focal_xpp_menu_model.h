/* The stock REC menu as Focal rows, shared by the bodies that keep it as menu tables
 * (menu_table_by_key by table key; rows are {key, child} pairs ending at the row-end key; a
 * resource record per row). A body supplies its table keys, the words of its resource records
 * and how a resource word becomes text; this library reads the tabs, rows and values. Read-only:
 * values are applied by the pages that edit them. */
#ifndef FOCAL_XPP_MENU_MODEL_H
#define FOCAL_XPP_MENU_MODEL_H

#include "focal_components.h"

struct menu_table;

struct Focalized_XppMenuModel {
    unsigned int first_tab_key;  /* table key of tab 0; tab n is first_tab_key + n */
    /* The table key of tab n when the body shows only some of its stock tabs (tab n is then the
     * n-th shown tab); 0 past the last. Null when tab n is first_tab_key + n. */
    unsigned int (*tab_key)(unsigned int tab);
    unsigned int tabs;
    unsigned int max_rows;       /* rows read per tab; a longer stock list is cut here */
    /* Property of a table that only groups rows (no setting): such a row opens and has no value;
     * 0 when the body has none. */
    unsigned int group_property;
    /* 1 when the table of a setting a row opens is a submenu page, whose rows are settings (POWER
     * MANAGEMENT) and which shows no value, not a picker with grouped choices; null when the body
     * shows every row's value. */
    int (*opens_page)(const void *setting_table);
    unsigned int title_word;     /* resource record word: tab title (on every row) */
    unsigned int caption_word;   /* resource record word: row caption */
    unsigned int value_word;     /* resource record word: caption of a value */
    /* Resource record word of a row's caption in a group's own table (the rows a row opens);
     * 0 when it is caption_word. */
    unsigned int group_caption_word;
    /* Resource record word of a value's description, shown with it by a body whose picker
     * describes the value in focus; 0 when the body's values have none. */
    unsigned int description_word;
    /* Resource record word of a value's stock icon id (0xff......), kept with each choice for
     * a body whose picker draws the icon; 0 when the body's values have none. */
    unsigned int icon_word;
    /* 1 when a choice whose value record names only a stock icon (a resource of icon_resource_first
     * or more, or a nonzero icon_word) is a valid choice with no text: the body draws its icon. */
    unsigned int icon_only_choices;
    /* Nonzero: a value with a description but neither a caption nor an icon is a valid choice, a
     * position of a scale stock draws as a slider (AF-C CUSTOM SETTING's TRACKING SENSITIVITY and
     * AF SPEED), and this is the resource record word of its text: the row value stock's own page
     * row draws for it ("+4" to "0", "+5" to "-5"). Its row key is not that number: stock stores
     * TRACKING SENSITIVITY's key 1 as 3 and shows AF SPEED's key 6 as -1. 0 refuses such a value. */
    unsigned int scale_word;
    unsigned int icon_resource_first;
    /* 1 when a group's value reads its caption from the group table's own record (the
     * (property, key) search answers the first row of the setting for a nested table's keys);
     * 0 reads it with the stock value search. */
    unsigned int group_caption;
    /* 1 when a value's state is stock's menucom_request answer (2 disables) and the choices are
     * not gated by the availability table, which does not list every value stock offers (IMAGE
     * QUALITY's RAW values); 0 gates by the availability table. */
    unsigned int use_menucom;
    /* 1 when a setting that holds none of its values still opens its picker (the current choice
     * is then the choice count); 0 refuses it. */
    unsigned int unheld_picker;
    /* 1 when a table whose rows each open a page of settings is itself a page that drills in, not
     * a picker; 0 treats only the page kinds opens_page names as pages. */
    unsigned int page_of_pages;
    /* The property of a setting whose rows are values that each lead to the same page of settings
     * (X-T3 ISO AUTO SETTING: AUTO1 to AUTO3): its picker lists the values, and the page of the
     * chosen one opens after it. 0 for none. */
    unsigned int page_picker_property;
    /* The property of a setting whose page the body draws itself, not as rows (X-T3 DATE/TIME).
     * 0 for none. */
    unsigned int editor_property;
    /* Nonzero: the property shared by a group of rows whose getter and applier pick the real
     * setting from the stock menu's open-row byte menu_function_button (LARGE INDICATORS DISP.
     * SETTING's L1 to R4); each row's key is its slot. */
    unsigned int slot_property;
    /* Nonzero: the property every FUNCTION (Fn) SETTING button row shares (UI_SETP_FUNC_SET). Its
     * getter and applier pick the button's own setting from ui_info_fn_index: the button stock's Fn
     * list has open, or the button last pressed while shooting (each button's handler writes it
     * before it runs the button's function). A model without fn_button leaves the rows unbound. */
    unsigned int fn_slot_property;
    /* The button ui_info_fn_index names for row `key` of `list`, the FUNCTION (Fn) SETTING list. It
     * is not the row key: stock's own list stores the key converted through the list's own
     * conversion table (see the X-Processor 4 model), and its getter and applier read that. */
    unsigned int (*fn_button)(const struct menu_table *list, unsigned int key);
    /* The UTF-8 text of a resource word; 0 when it names none. */
    int (*text)(unsigned int resource, char *out, unsigned int capacity);
    /* 1 when the stock menu draws row `item` of the table with `property` dimmed (not choosable);
     * null when the body shows every row choosable. */
    int (*row_disabled)(unsigned int property, unsigned int item);
    /* 1 when the stock menu leaves row `item` of the table with `property` out of its list (the row
     * state its list builder counts out); null when the body lists every row. Row indices of the
     * model, paths included, count only the rows listed. */
    int (*row_hidden)(unsigned int property, unsigned int item);
    /* 1 when the stock menu applies a value as its picker's focus moves (the table of the setting
     * the row opens, a struct menu_table, says so); null when no picker of the body does. */
    int (*live_picker)(const void *setting_table);
};

/* The table key of tab `tab`, or 0 when there is no such tab. */
unsigned int Focalized_xppMenuTabKey(const struct Focalized_XppMenuModel *model, unsigned int tab);
/* The table row `raw` of `table` opens: its child, or for a mod page row whose child only carries
 * the row's current-value caption (xpp_menu_property_page) the page itself. The model reads every
 * row's child through it, so such a row drills into its page; its value comes from the caption. */
const struct menu_table *Focalized_xppRowChild(const struct menu_table *table, unsigned int raw);
/* 1 when row `raw` of `table` is a stock placeholder (no caption, "__DUMMY__" as its value): the
 * model never lists it. */
int Focalized_xppPlaceholderRow(const struct Focalized_XppMenuModel *model,
                                const struct menu_table *table, unsigned int raw);
/* The index in `table` of its listed row `shown`, or UINT_MAX past the last listed row. */
unsigned int Focalized_xppRawRow(const struct Focalized_XppMenuModel *model,
                                 const struct menu_table *table, unsigned int shown);
/* Between Begin and End, the rows the body hides are asked once per table: a refresh holds them so
 * its index conversions do not repeat the row state requests. The hidden rows must not change
 * meanwhile. */
void Focalized_xppRowMasksBegin(void);
void Focalized_xppRowMasksEnd(void);
/* The outermost pass that reads now, 0 outside one: a setting is read, never applied, inside. */
unsigned int Focalized_xppRowMasksPass(void);
unsigned int Focalized_xppMenuRowCount(const struct Focalized_XppMenuModel *model, unsigned int tab);
int Focalized_xppMenuTabTitle(const struct Focalized_XppMenuModel *model, unsigned int tab,
                              char *out, unsigned int capacity);
/* Row `row` of `tab`: its caption and, when it shows one, its current value. 1 when filled, 0
 * past the end or when stock has no caption for it. */
int Focalized_xppMenuRow(const struct Focalized_XppMenuModel *model, unsigned int tab,
                         unsigned int row, struct Focal_Row *out);
/* The setting property row `row` of `tab` opens, or 0 for a group of rows. */
unsigned int Focalized_xppMenuRowProperty(const struct Focalized_XppMenuModel *model,
                                          unsigned int tab, unsigned int row);
unsigned int Focalized_xppMenuRowKey(const struct Focalized_XppMenuModel *model,
                                     unsigned int tab, unsigned int row);

/* A list below a tab: the rows of the group a row opens, `path` being the row index taken at each
 * level from the tab's list (`depth` 0 is the tab's own list). Rows of a group are read from the
 * group's own table; a row of it that has a setting property shows that setting's value. */
#define FOCALIZED_XPP_MENU_DEPTH 3u
unsigned int Focalized_xppMenuListCount(const struct Focalized_XppMenuModel *model,
                                        unsigned int tab, const unsigned char *path,
                                        unsigned int depth);
int Focalized_xppMenuListRow(const struct Focalized_XppMenuModel *model, unsigned int tab,
                             const unsigned char *path, unsigned int depth, unsigned int row,
                             struct Focal_Row *out);
/* The setting property row `row` of the list opens, or 0 for a group of rows. */
unsigned int Focalized_xppMenuListProperty(const struct Focalized_XppMenuModel *model,
                                           unsigned int tab, const unsigned char *path,
                                           unsigned int depth, unsigned int row);
/* 1 when row `row` of the list opens a picker of values that each lead to a page (the body's
 * page_picker_property). */
int Focalized_xppMenuPagePicker(const struct Focalized_XppMenuModel *model, unsigned int tab,
                                const unsigned char *path, unsigned int depth, unsigned int row);
/* 1 when row `row` of the list opens a page the body draws itself (the body's editor_property). */
int Focalized_xppMenuValueEditor(const struct Focalized_XppMenuModel *model, unsigned int tab,
                                 const unsigned char *path, unsigned int depth, unsigned int row);
/* Word `word` of the record of the current value of the setting row `row` opens, read from the
 * setting's own table; 0 when it holds none. */
unsigned int Focalized_xppMenuListValueWord(const struct Focalized_XppMenuModel *model,
                                            unsigned int tab, const unsigned char *path,
                                            unsigned int depth, unsigned int row, unsigned int word);
/* A setting stock edits as a row of fields chosen together instead of a list: a table of a page
 * kind whose rows have no caption of their own and each open a table of plain values (MOUNT
 * ADAPTOR's three focal length digits, the INTERVAL TIMER SHOOTING numbers, ADV. FILTER's two
 * lists). Each field's values are ranked by key, so a field steps through them in key order.
 *
 * A field stock names has the name in another word of its row's record, as every body's tables have it (X-T3 5.11,
 * X-T4 2.12, X-E4 2.01, X-S10 3.11): the title word when each row has a title of its own (AF-C CUSTOM SETTINGS:
 * TRACKING SENSITIVITY, SPEED TRACKING SENSITIVITY, ZONE AREA SWITCHING; the description word is the sentence that
 * explains the field), else the description word (GRAIN EFFECT: ROUGHNESS and SIZE, whose rows both have the page's
 * title). Digits and the other groups have neither. A list row that is a field has its name as its label. */
#define FOCALIZED_XPP_MAX_FIELDS 8u
struct Focalized_XppField {
    const void *table;           /* the field's table of values (struct menu_table) */
    unsigned int property, count; /* its property and how many values it holds */
    unsigned int name;           /* the resource word of the name stock writes at the field, 0 for none */
};
struct Focalized_XppFields {
    unsigned int count;
    struct Focalized_XppField field[FOCALIZED_XPP_MAX_FIELDS];
};
/* 1 when row `row` of the list opens a field group, filling `out`. */
int Focalized_xppMenuFieldGroup(const struct Focalized_XppMenuModel *model, unsigned int tab,
                                const unsigned char *path, unsigned int depth, unsigned int row,
                                struct Focalized_XppFields *out);
/* 1 when the table row `row` opens holds only fields, whatever its kind (a table stock draws on a screen of
 * its own, as MONOCHROMATIC COLOR's grid of two values, has them too), filling `out`. */
int Focalized_xppMenuRowFields(const struct Focalized_XppMenuModel *model, unsigned int tab,
                               const unsigned char *path, unsigned int depth, unsigned int row,
                               struct Focalized_XppFields *out);
/* The key of the value ranked `rank` (by key) in the field, the rank of `key`, and the text of the
 * value ranked `rank`; the rank is -1 and the text absent when the field holds no such value. */
unsigned int Focalized_xppFieldKey(const struct Focalized_XppField *field, unsigned int rank);
int Focalized_xppFieldRank(const struct Focalized_XppField *field, unsigned int key);
int Focalized_xppFieldText(const struct Focalized_XppMenuModel *model,
                           const struct Focalized_XppField *field, unsigned int rank, char *out,
                           unsigned int capacity);
/* The resource word of the value ranked `rank` (a message id, or an icon id for a value stock draws
 * as an icon). */
unsigned int Focalized_xppFieldResource(const struct Focalized_XppMenuModel *model,
                                        const struct Focalized_XppField *field, unsigned int rank);
/* Apply the value ranked `rank` of the field through the stock path. 1 when it was applied. */
int Focalized_xppFieldApply(const struct Focalized_XppField *field, unsigned int rank);
/* The two keys of a check box setting. Stock draws the box checked for key 0: on its DISP. CUSTOM
 * SETTING page the items it shows on the shooting screen hold key 0, and MENU/OK on an unchecked
 * row stores key 0 and checks it; its Expo. DISP. (LARGE INDICATORS DISP. SETTING) and FUNCTION
 * SELECTION (LOCK) pages do the same. */
enum {
    FOCALIZED_XPP_CHECK_BOX_KEY_ON = 0,
    FOCALIZED_XPP_CHECK_BOX_KEY_OFF = 1,
};
/* 1 when row `row` of the list is a check box: a setting of a page kind whose two values, keys 0 and
 * 1, have no caption and no icon (stock's DISP. CUSTOM SETTING and FUNCTION SELECTION lists).
 * Fills the property and whether the box is checked (the setting holds
 * FOCALIZED_XPP_CHECK_BOX_KEY_ON). */
int Focalized_xppMenuToggle(const struct Focalized_XppMenuModel *model, unsigned int tab,
                            const unsigned char *path, unsigned int depth, unsigned int row,
                            unsigned int *property, unsigned int *checked);
/* MENU/OK on the check box row: the other key of its setting is applied. 1 when applied, 0 when it was
 * refused or the row is not a check box. */
int Focalized_xppMenuToggleApply(const struct Focalized_XppMenuModel *model, unsigned int tab,
                                 const unsigned char *path, unsigned int depth, unsigned int row);
/* 1 when stock's menucom disables value `key` of `property` in the camera's present state: the
 * choice is shown disabled, and a check box is dimmed when both values are refused. */
int Focalized_xppChoiceRefused(unsigned int property, unsigned int key);
/* 1 when a check box is locked: menucom disables both values, or stock's availability table for the
 * present record mode lists the property yet allows fewer than both values. Its row is dimmed and OK
 * on it is ignored. */
int Focalized_xppToggleRefused(unsigned int property);
/* Apply value `key` of `property` through the stock path, as a one-choice list does. 1 when applied. */
int Focalized_xppKeyApply(unsigned int property, unsigned int key);
/* The same for a setting whose stock list is table `table` (its index): the apply also counts as read back
 * when stock's own list holds the row (Focalized_xppListedKey). */
int Focalized_xppTableKeyApply(unsigned int table, unsigned int property, unsigned int key);
/* The property whose current value row `row` shows, also for a setting that opens a page of
 * settings; 0 for a group of rows. */
unsigned int Focalized_xppMenuListValueProperty(const struct Focalized_XppMenuModel *model,
                                                unsigned int tab, const unsigned char *path,
                                                unsigned int depth, unsigned int row);

/* The values an enumerated setting row offers, read from the stock value table the row opens:
 * each choice is a row key of that table with its stock caption resource. A table row with no
 * caption of its own that opens a child table (Film Simulation's ACROS and Monochrome filters)
 * stands for that child's rows, which carry the child's property and the parent row's key,
 * selected first as stock does. */
/* The longest list: an Fn assignment list, the stock functions followed by one row for each
 * lib/menu entry that offers itself on Fn buttons. The X-S10 3.11 lists 71 stock functions and its
 * lib/menu holds 64 entries (135); the X-T3 5.11 lists 56 with 46 entries. A list longer than this
 * opens no picker. */
#define FOCALIZED_XPP_MAX_CHOICES 136u
/* Rows read from a value list before its end key: above the longest one. */
#define FOCALIZED_XPP_VALUE_ROWS 256u
/* Which stock gate a choice answers to. A menu row's choices are gated by the stock availability
 * table (avail_is_allowed). A choice a caller builds from another stock table (the Q popup of
 * LCD brightness) names its own policy: stock commits that table's keys through the setparam
 * path without the availability table, which has no entry for the property. */
enum Focalized_XppAvailability {
    FOCALIZED_XPP_AVAILABILITY_STOCK_TABLE = 0,
    FOCALIZED_XPP_AVAILABILITY_UNGATED,
};
struct Focalized_XppChoice {
    unsigned int key, resource, property, parent_key;
    unsigned int description; /* resource of the value's description, 0 for none */
    unsigned int icon;        /* the value's stock icon id (the model's icon_word), 0 for none */
    unsigned char numbered;     /* 1 for a position of a scale (no stock caption): `resource` is the
                                   model's scale_word of its record, the number stock's row draws */
    unsigned char allowed;
    unsigned char availability; /* enum Focalized_XppAvailability */
    unsigned char keep_open;    /* 1 when choosing it shows the picker again on the rows it now lists */
};
struct Focalized_XppChoices {
    unsigned int property;       /* the setting's property */
    unsigned int count, allowed_count;
    unsigned int current;        /* index of the choice in use; the count when none is */
    unsigned int mod;            /* 1 for a row a mod declares: chosen by the mod's own handler */
    unsigned int live;           /* 1 when stock's picker applies the focused choice as focus moves */
    unsigned int capacity;       /* rows `choice` holds */
    unsigned int slot;           /* key of the row that owns a slot property; 0 otherwise */
    volatile unsigned char *slot_byte; /* stock's open-row byte the slot selects; 0 for none */
    unsigned char slot_button;   /* what slot_byte holds while stock has the row open */
    unsigned int table;          /* key of the stock table that lists the values; 0 for none */
    struct Focalized_XppChoice *choice; /* storage the owner binds; only the rows it lists are kept */
};
/* Bind `storage` (`capacity` rows) to `choices` and clear both. Every owner binds before use, so a
 * short list (the Q menu's) does not pay for the longest one. */
void Focalized_xppChoicesBind(struct Focalized_XppChoices *choices,
                              struct Focalized_XppChoice *storage, unsigned int capacity);
/* The row key stock's own list shows for `property` in its table `table` (menu_shown_value): for
 * most settings the stored value, but not for all (the X-S10's ISO stores an AUTO profile as a
 * mode-dependent code that names a fixed-ISO row's value, and stock's list reads AUTO1..3 back
 * from it). The stock row-list end key when the body's target locates no such routine. */
unsigned int Focalized_xppListedKey(unsigned int table, unsigned int property);

/* The choices of row `row` of the list `path`/`depth` names. 1 when the row is an enumerated
 * setting every choice of which has a stock caption and stock holds one of them; 0 for a group
 * of rows, a row with no setting and any other kind of row (an action, a numeric range). */
int Focalized_xppMenuChoices(const struct Focalized_XppMenuModel *model, unsigned int tab,
                             const unsigned char *path, unsigned int depth, unsigned int row,
                             struct Focalized_XppChoices *out);
/* The same for the setting `property` whose stock row a mod hides (xpp_menu_hidden_setting); 0 when
 * no hidden row edits it. */
int Focalized_xppHiddenChoices(const struct Focalized_XppMenuModel *model, unsigned int property,
                               struct Focalized_XppChoices *out);
/* The UTF-8 caption of a choice; 1 when written. */
int Focalized_xppMenuChoiceText(const struct Focalized_XppMenuModel *model,
                                const struct Focalized_XppChoice *choice, char *out,
                                unsigned int capacity);
/* The UTF-8 description of a choice (a stock value's record word the model names, a mod value's
 * own text); 1 when written, 0 when the choice has none. */
int Focalized_xppMenuChoiceDescription(const struct Focalized_XppMenuModel *model,
                                       const struct Focalized_XppChoice *choice, char *out,
                                       unsigned int capacity);
/* Apply choice `index` the way the stock menu does: its parent row's value first, then the
 * choice, each recorded as UI_EXE_SETPARAM and applied by the stock applier, then the stock
 * publish. 1 when applied, 0 when stock refuses it (not allowed, a failed dependency check, or
 * the UI is not in REC). */
int Focalized_xppMenuApplyChoice(const struct Focalized_XppChoices *choices, unsigned int index);
/* The value stock holds for the row the choices were listed for (Focalized_xppSettingGet of its
 * property, read for the row's own button when the property is a shared slot property). */
unsigned int Focalized_xppChoicesHeld(const struct Focalized_XppChoices *choices);
/* The same apply. For a choice in a group, `*group_held` receives the key the choice's own
 * property read once the parent row was written and before the choice was: stock's parent row
 * takes the choice its group holds, so this is that choice, whichever property the record mode
 * in use keeps it in (X-S10 3.11's film applier 0x020fe934 stores a film and filters of their own
 * for the AUTO and scene record modes and for movie). Left alone for a choice in no group and when
 * stock refused before the parent row. */
int Focalized_xppMenuApplyGroupChoice(const struct Focalized_XppChoices *choices,
                                      unsigned int index, unsigned int *group_held);

/* The choice a live picker (`live` of its choices) has applied. Stock's own list shows a group of
 * choices (Film Simulation's ACROS and Monochrome filters) as one row, which takes the filter the
 * group remembers, and changes that filter only inside the group's own list. A picker that lists
 * every filter applies one as that list does, the only stock path that shows the filter (the film
 * setting's own keys for the filters store it as well), so the group's filter follows the focus
 * while it is in the group. When the focus goes on to a choice outside the group, the group first
 * takes back the choice it held before the focus came: only a filter the picker is left on stays
 * with its group. A picker that gives its opening choice back (BACK) applies it here as well, so
 * the group the focus was in has its own back before the opening choice returns. */
struct Focalized_XppLivePicker {
    unsigned int applied; /* the choice the camera holds; the count when it holds none of them */
    /* The choice the applied choice's group held before the focus came to the group (the choice
     * the picker opened on, for its group); the count for a choice in no group and for a group
     * that held none of its choices. */
    unsigned int group_held;
};
/* The picker opens on the choice stock holds. */
void Focalized_xppLiveOpen(const struct Focalized_XppChoices *choices,
                           struct Focalized_XppLivePicker *live);
/* Apply choice `index` (Focalized_xppMenuApplyChoice) for the focus that came to it. 1 when the
 * camera holds it. 0 when stock refuses it, or refuses the choice a group it leaves takes back:
 * `applied` then names what the camera holds. */
int Focalized_xppLiveApply(const struct Focalized_XppChoices *choices,
                           struct Focalized_XppLivePicker *live, unsigned int index);

/* The page keeps what it applied. Stock's menu checkpoints its settings when a list opens and at
 * each MENU/OK, and a mod's extra choice of a stock setting (a film film-sims adds) is saved to the
 * card at that checkpoint (lib/menu-stock-choices). The page runs without stock's menu, so it
 * names the moments itself: the page opened, a picker or editor closed, the page closed. The
 * first call records what is held; a later one requests the card save of a mod's choice that
 * changed since. The focus moving in a live picker is none of these moments. Nothing on a build
 * without that library. */
void Focalized_xppMenuKept(void);

/* The UTF-8 label a mod's declaration gives value `index` of the row that owns `property`
 * (lib/menu's xpp_menu_property_label); 1 when written. */
int Focalized_xppModValueText(unsigned int property, unsigned int index, char *out,
                              unsigned int capacity);

/* The key a setting row shows: stock's effective value, or the extra key of a stock choice a
 * mod serves (lib/menu-stock-choices). */
unsigned int Focalized_xppShownKey(unsigned int property);
/* Stock's open-row byte from which the getter and applier of the shared `property` (the model's
 * slot_property or fn_slot_property) pick the real setting, and through `button` what the byte
 * holds while stock has row `key` of `list` open: the key itself for an L1 to R4 row, the model's
 * fn_button for an Fn button row. 0 when `property` shares none or the body does not locate the
 * byte. */
volatile unsigned char *Focalized_xppSlotByte(const struct Focalized_XppMenuModel *model,
                                              const struct menu_table *list, unsigned int property,
                                              unsigned int key, unsigned char *button);
/* The key row `key` of `list` shows for `property`: for a shared property, read with stock's
 * open-row byte naming the row's button and put back after, so a list leaves the byte as stock
 * left it; for any other, Focalized_xppShownKey. */
unsigned int Focalized_xppSlotShownKey(const struct Focalized_XppMenuModel *model,
                                       const struct menu_table *list, unsigned int property,
                                       unsigned int key);
/* The stock key `key` stands on: the key itself, or the like row's key of a mod's extra one. */
unsigned int Focalized_xppStockKey(unsigned int property, unsigned int key);

/* Nonzero while the page shows a SET UP list. Stock runs those lists in SET-UP mode, where a
 * setting's getter answers the stored property; in REC (the mode the page itself runs in) several
 * getters (APERTURE UNIT, DUAL DISPLAY, AF-C) force a value or read the INPUT copy instead. */
extern unsigned char Focalized_xppSetupReads;

/* Stock's effective value of a setting, read in the mode the page in view belongs to. */
unsigned int Focalized_xppSettingGet(unsigned int property);

/* The key of `property` that a row of tab `tab` shows. It is the key the setting holds, or, when that is no
 * key of the setting's own rows (an ISO AUTO profile's stored code), the row stock's own list holds: the same
 * rule a row's value caption follows, for the row's icon or short value. */
unsigned int Focalized_xppMenuTabShownKey(const struct Focalized_XppMenuModel *model, unsigned int tab,
                                          unsigned int property);

/* Word `word` of the record of `value` in a list a row of tab `tab`'s setting `property` opens, while the setting
 * holds it and lists no such row itself: a film with filters (ACROS, MONOCHROME). 0 for any other value. */
unsigned int Focalized_xppMenuTabGroupWord(const struct Focalized_XppMenuModel *model, unsigned int tab,
                                           unsigned int property, unsigned int value, unsigned int word);

/* Stock's row state (menucom_request) of an item, asked in the mode the list in view belongs to. */
int Focalized_xppRowState(unsigned int property, unsigned int item);
/* Ask stock again for a row state kept in this pass: after a change that moves one. */
void Focalized_xppRowStatesForget(void);
/* X-Processor 4: until the end, a value's row state is asked only for the value `held` and for the others
 * until one of them can be chosen; the rest answer as if they could. Enough to draw a value and to know
 * whether it can change; the list itself may hold values stock leaves out. */
void Focalized_xppRowStatesBrief(unsigned int held);
void Focalized_xppRowStatesBriefEnd(void);

#endif
