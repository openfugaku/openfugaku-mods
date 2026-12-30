#include "focal_xpp_menu_model.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_property.h"
#include <limits.h>
#include <string.h>

#define ROW_END (INT_MAX - 1) /* stock row-list end key */

/* Stock calls are long calls: the X-T20 mod region ends more than 32 MiB above the low stock
 * code (menu_table_by_key at 0x00beeab8), out of a direct branch's reach, and mod regions
 * refuse linker stubs. */
extern struct menu_table *menu_table_by_key(unsigned int key) __attribute__((long_call));
extern unsigned int menu_row_resource(unsigned int key, unsigned int row, unsigned int field)
    __attribute__((long_call));
extern unsigned int menu_value_resource(unsigned int key, unsigned int property,
                                        unsigned int value, unsigned int field)
    __attribute__((long_call));
extern unsigned int setp_effective_get(unsigned int property) __attribute__((long_call));
/* The L1 to R4 row the stock menu has open: the shared slot property's getter and applier pick the
 * real setting from it. */
extern volatile unsigned char menu_function_button __attribute__((weak));
extern int xpp_menu_stock_extra(unsigned int setting, unsigned int *key) __attribute__((weak));
/* The row stock's own list puts its cursor on: menu_shown_value(1, 1, table key, property). */
extern unsigned int menu_shown_value(unsigned int mode, unsigned int query, unsigned int table,
                                     unsigned int property) __attribute__((weak, long_call));

#define UI_MODE_REC 3u
#define UI_MODE_SETUP_REC 5u
extern volatile unsigned char ui_mode;
extern int menucom_request(unsigned int property, unsigned int item);
unsigned char Focalized_xppSetupReads;

#ifdef FOCAL_XT3_MENU_STORED_CHOICES
extern unsigned int setp_get(unsigned int property, unsigned int index) __attribute__((long_call));
extern unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int in, unsigned int out)
    __attribute__((long_call));

/* Stock's getter answers a few settings with the choice that is stored only while stock's own menu is open, and
 * with the value now in effect otherwise: the eye setting reads EYE OFF while face detection is off, where stock's
 * menu keeps showing the eye choice. The X-T4 2.12's answers no exposure mode (0x5ba) unless its own check
 * passes. A target names them (FOCAL_XT3_MENU_STORED_CHOICES, a list); they are read
 * here as the getter reads them with that menu open. */
static int stored_choice(unsigned int property)
{
    static const unsigned short named[] = {FOCAL_XT3_MENU_STORED_CHOICES};
    unsigned int at;
    for (at = 0; at < sizeof named / sizeof named[0]; ++at)
        if (named[at] == property) return 1;
    return 0;
}
#endif

/* The read is one synchronous call in the ui task: the mode byte stays at SET-UP for its length
 * only, as stock's menu keeps it for the whole SET UP list. */
unsigned int Focalized_xppSettingGet(unsigned int property)
{
    unsigned int value;
#ifdef FOCAL_XT3_MENU_STORED_CHOICES
    if (stored_choice(property)) return conv_lookup(property, setp_get(property, 0), 1, 0);
#endif
    if (!Focalized_xppSetupReads || ui_mode != UI_MODE_REC) return setp_effective_get(property);
    ui_mode = UI_MODE_SETUP_REC;
    value = setp_effective_get(property);
    ui_mode = UI_MODE_REC;
    return value;
}

/* Stock's row state of an item, asked as the list in view asks it. A SET UP list's rows are asked in SET-UP
 * mode on a body that names FOCAL_XT3_MENU_SETUP_MODE: stock's SET UP menu shows a row its REC answer
 * disables (X-S10 3.11 PREVIEW EXP./WB IN MANUAL MODE away from the M position: 2 in REC, 0 in SET-UP). */
static int row_state(unsigned int property, unsigned int item)
{
#ifdef FOCAL_XT3_MENU_SETUP_MODE
    int state;
    if (!Focalized_xppSetupReads || ui_mode != UI_MODE_REC) return menucom_request(property, item);
    ui_mode = UI_MODE_SETUP_REC;
    state = menucom_request(property, item);
    ui_mode = UI_MODE_REC;
    return state;
#else
    return menucom_request(property, item);
#endif
}

#ifdef XP4_TARGET
/* The last answers of the pass that holds the row masks. A value's row state is asked twice, for
 * whether stock lists it and for whether it can be chosen, and a group's once more for each of its
 * values; each question is some thousand instructions, and a Q page asks about every value of its
 * tiles. A pass only reads settings; what changes an answer inside one (the open button's byte)
 * calls Focalized_xppRowStatesForget. */
enum { ROW_STATES = 16 };
static struct {
    unsigned int pass;
    struct { unsigned int property, item; int state; unsigned char kept, setup; } of[ROW_STATES];
} row_states;

void Focalized_xppRowStatesForget(void) { row_states.pass = 0; }

static struct { unsigned int held; unsigned char on, found; } brief;

void Focalized_xppRowStatesBrief(unsigned int held)
{
    brief.held = held;
    brief.on = 1;
    brief.found = 0;
}

void Focalized_xppRowStatesBriefEnd(void) { brief.on = 0; }

static int kept_row_state(unsigned int property, unsigned int item);

int Focalized_xppRowState(unsigned int property, unsigned int item)
{
    enum { CHOOSABLE = 0, DISABLED = 2, HIDDEN = 3 };
    int state;
    if (!brief.on || item == brief.held) return kept_row_state(property, item);
    if (brief.found) return CHOOSABLE;
    state = kept_row_state(property, item);
    brief.found = state != DISABLED && state != HIDDEN;
    return state;
}

static int kept_row_state(unsigned int property, unsigned int item)
{
    const unsigned int pass = Focalized_xppRowMasksPass(), at = (item + property * 7u) % ROW_STATES;
    const unsigned char setup = Focalized_xppSetupReads != 0;
    int state;
    if (!pass) return row_state(property, item);
    if (row_states.pass != pass) {
        memset(&row_states, 0, sizeof row_states);
        row_states.pass = pass;
    }
    if (row_states.of[at].kept && row_states.of[at].property == property && row_states.of[at].item == item &&
        row_states.of[at].setup == setup)
        return row_states.of[at].state;
    state = row_state(property, item);
    row_states.of[at].property = property;
    row_states.of[at].item = item;
    row_states.of[at].state = state;
    row_states.of[at].setup = setup;
    row_states.of[at].kept = 1;
    return state;
}
#else
void Focalized_xppRowStatesForget(void) {}
void Focalized_xppRowStatesBrief(unsigned int held) { (void)held; }
void Focalized_xppRowStatesBriefEnd(void) {}

int Focalized_xppRowState(unsigned int property, unsigned int item) { return row_state(property, item); }
#endif

unsigned int Focalized_xppShownKey(unsigned int property)
{
    unsigned int key;
    if (xpp_menu_stock_extra && xpp_menu_stock_extra(property, &key)) return key;
    return Focalized_xppSettingGet(property);
}

unsigned int Focalized_xppListedKey(unsigned int table, unsigned int property)
{
    unsigned int key;
    if (!&menu_shown_value) return ROW_END;
#ifdef FOCAL_XT3_MENU_SETUP_MODE
    /* A SET UP list's row is asked in SET-UP mode, like its value (Focalized_xppSettingGet). The apply of a
     * chosen row reads this back too (FM_Xp4SettingRows.shown_key), so a row whose REC getter answers a forced
     * value is held once stock's SET UP list holds it: X-S10 3.11 APERTURE UNIT FOR CINEMA LENS reads the
     * second row in REC whatever is stored, and an apply of the first row that read only the REC getter wrote
     * the second row back. The apply itself stays in REC, where stock also brings the shooting state up to
     * date. */
    if (Focalized_xppSetupReads && ui_mode == UI_MODE_REC) {
        ui_mode = UI_MODE_SETUP_REC;
        key = menu_shown_value(1u, 1u, table, property);
        ui_mode = UI_MODE_REC;
        return key;
    }
#endif
    key = menu_shown_value(1u, 1u, table, property);
    return key;
}

unsigned int Focalized_xppMenuTabKey(const struct Focalized_XppMenuModel *model, unsigned int tab)
{
    if (tab >= model->tabs) return 0;
    return model->tab_key ? model->tab_key(tab) : model->first_tab_key + tab;
}

static struct menu_table *tab_table(const struct Focalized_XppMenuModel *model, unsigned int tab)
{
    struct menu_table *table;
    unsigned int key = Focalized_xppMenuTabKey(model, tab);
    if (!key) return 0;
    table = menu_table_by_key(key);
    return table && table->rows && table->resources ? table : 0;
}

/* While a pass holds the row masks (Focalized_xppRowMasksBegin..End), which rows of a table the
 * body hides are asked once per table, not once per index conversion. A few tables are held at
 * once (the tab's and its open pages'); the oldest is replaced. 16 bytes of RAM per table. */
#ifdef XP4_TARGET
enum { ROW_MASK_TABLES = 8, ROW_MASK_ROWS = 64 };
#else
enum { ROW_MASK_TABLES = 4, ROW_MASK_ROWS = 64 };
#endif
struct RowMask {
    const struct menu_table *table;
    unsigned long long hidden;
};
static struct RowMask row_masks[ROW_MASK_TABLES];
static unsigned int row_masks_next;
static int row_masks_held;
static unsigned int row_masks_passes;

/* Passes nest: the outermost Begin clears the masks and the outermost End releases them. */
void Focalized_xppRowMasksBegin(void)
{
    if (!row_masks_held) {
        memset(row_masks, 0, sizeof row_masks);
        row_masks_next = 0;
        if (!++row_masks_passes) row_masks_passes = 1;
    }
    ++row_masks_held;
}

void Focalized_xppRowMasksEnd(void)
{
    if (row_masks_held) --row_masks_held;
}

unsigned int Focalized_xppRowMasksPass(void) { return row_masks_held ? row_masks_passes : 0; }

static int row_is_hidden(const struct Focalized_XppMenuModel *model,
                         const struct menu_table *table, unsigned int raw)
{
    return Focalized_xppPlaceholderRow(model, table, raw) ||
           (model->row_hidden && model->row_hidden(table->property, (unsigned int)table->rows[raw].key));
}

static struct RowMask *row_mask(const struct Focalized_XppMenuModel *model,
                                const struct menu_table *table)
{
    unsigned int i, raw;
    struct RowMask *slot;
    if (!row_masks_held || model->max_rows > ROW_MASK_ROWS) return 0;
    for (i = 0; i < ROW_MASK_TABLES; ++i)
        if (row_masks[i].table == table) return &row_masks[i];
    slot = &row_masks[row_masks_next];
    row_masks_next = (row_masks_next + 1u) % ROW_MASK_TABLES;
    slot->table = table;
    slot->hidden = 0;
    for (raw = 0; raw < model->max_rows; ++raw) {
        unsigned int key = (unsigned int)table->rows[raw].key;
        if (key == ROW_END) break;
        if (row_is_hidden(model, table, raw)) slot->hidden |= 1ull << raw;
    }
    return slot;
}

/* Walk table->rows once: resolve `target` when `count_out` is 0, else store total shown rows. */
static unsigned int scan_rows(const struct Focalized_XppMenuModel *model,
                              const struct menu_table *table, unsigned int target,
                              unsigned int *count_out)
{
    unsigned int raw, seen = 0;
    struct RowMask *mask;
    if (count_out) *count_out = 0;
    if (!table || !table->rows) return UINT_MAX;
    mask = row_mask(model, table);
    for (raw = 0; raw < model->max_rows; ++raw) {
        unsigned int key = (unsigned int)table->rows[raw].key;
        if (key == ROW_END) break;
        if (mask ? ((mask->hidden >> raw) & 1u) : row_is_hidden(model, table, raw)) continue;
        if (!count_out && seen == target) return raw;
        ++seen;
    }
    if (count_out) *count_out = seen;
    return UINT_MAX;
}

/* Row `shown` of the rows stock lists: the table's rows without those the body's row_hidden
 * rule removes, as stock's list builder counts them. The index in the table, or UINT_MAX past the
 * last shown row. Every row index of this model is a shown row; a table index never leaves it. */
unsigned int Focalized_xppRawRow(const struct Focalized_XppMenuModel *model,
                                 const struct menu_table *table, unsigned int shown)
{
    return scan_rows(model, table, shown, 0);
}

static unsigned int shown_rows(const struct Focalized_XppMenuModel *model,
                               const struct menu_table *table)
{
    unsigned int count = 0;
    scan_rows(model, table, 0, &count);
    return count;
}

unsigned int Focalized_xppMenuRowCount(const struct Focalized_XppMenuModel *model, unsigned int tab)
{
    struct menu_table *table = tab_table(model, tab);
    return table ? shown_rows(model, table) : 0;
}

int Focalized_xppMenuTabTitle(const struct Focalized_XppMenuModel *model, unsigned int tab,
                              char *out, unsigned int capacity)
{
    unsigned int resource;
    if (!tab_table(model, tab) || !Focalized_xppMenuRowCount(model, tab)) return 0;
    resource = menu_row_resource(Focalized_xppMenuTabKey(model, tab), 0, model->title_word);
    return resource && model->text(resource, out, capacity);
}

const struct menu_table *Focalized_xppRowChild(const struct menu_table *table, unsigned int raw)
{
    const struct menu_table *child = (const struct menu_table *)table->rows[raw].child;
    const struct menu_table *page = child ? xpp_menu_property_page(child->property) : 0;
    return page ? page : child;
}

/* 1 when the setting is a submenu page: a table of a page kind (the body says which) with a row
 * that opens a table of its own, or a table whose rows each open such a page (EDIT/SAVE CUSTOM
 * SETTING's slots); its rows are settings, not values, so it has no value caption. */
static int has_nested_settings(const struct Focalized_XppMenuModel *model,
                               const struct menu_table *setting)
{
    unsigned int index;
    int page = model->opens_page && model->opens_page(setting);
    if (!setting->rows) return 0;
    if (model->page_picker_property && setting->property == model->page_picker_property) return 0;
    for (index = 0; index < model->max_rows; ++index) {
        const struct menu_table *child;
        if ((unsigned int)setting->rows[index].key == ROW_END) break;
        child = Focalized_xppRowChild(setting, index);
        if (child && child->rows && (page || (model->page_of_pages && has_nested_settings(model, child)))) return 1;
    }
    return 0;
}

/* The weak L1 to R4 byte stays at address 0 on a body that does not locate it; reading 0 faults once
 * the firmware has moved its exception vectors, so the address is tested before any access. Stock's
 * L1 to R4 list stores its cursor's row key there. The Fn button byte is the target's
 * menu_layout.ui_info.fn_index (lib/menu's generated layout, which every body building this model
 * locates): the button stock's Fn list has open, or the one last pressed while shooting, from which
 * UI_SETP_FUNC_SET's getter and applier pick the button's own setting. Stock's Fn list stores a
 * conversion of its cursor's row key there, which the model's fn_button answers. */
volatile unsigned char *Focalized_xppSlotByte(const struct Focalized_XppMenuModel *model,
                                              const struct menu_table *list, unsigned int property,
                                              unsigned int key, unsigned char *button)
{
    if (!property) return 0;
    if (property == model->slot_property && &menu_function_button) {
        *button = (unsigned char)key;
        return &menu_function_button;
    }
    if (property == model->fn_slot_property && model->fn_button) {
        *button = (unsigned char)model->fn_button(list, key);
        return XPP_UI_INFO_FN_INDEX;
    }
    return 0;
}

unsigned int Focalized_xppSlotShownKey(const struct Focalized_XppMenuModel *model,
                                       const struct menu_table *list, unsigned int property,
                                       unsigned int key)
{
    unsigned char button, was;
    volatile unsigned char *byte = Focalized_xppSlotByte(model, list, property, key, &button);
    unsigned int shown;
    if (!byte) return Focalized_xppShownKey(property);
    was = *byte;
    *byte = button;
    shown = Focalized_xppShownKey(property);
    *byte = was;
    return shown;
}

/* The current value of a setting row: a mod's row shows the label its declaration gives the
 * value, any other the stock caption of the value. */
/* The record of value `value` in the setting's own rows: stock's (property, key)
 * search (menu_value_resource) only reaches a setting near the top of its tab, not one inside a
 * page of a page (ISO AUTO SETTING's DEFAULT SENSITIVITY), whose own table answers. 0 when the
 * setting holds no such value. A value list is read to its end key, not to the model's max_rows,
 * which bounds a tab's rows: an Fn function list is longer (X-E4 65 rows, X-T4 67, X-S10 71), and
 * a button holding one of its last functions would show no value. */
static const unsigned int *setting_value_record(const struct menu_table *setting, unsigned int value)
{
    unsigned int index;
    if (!setting || !setting->rows || !setting->resources) return 0;
    for (index = 0; index < FOCALIZED_XPP_VALUE_ROWS; ++index) {
        if ((unsigned int)setting->rows[index].key == ROW_END) break;
        if ((unsigned int)setting->rows[index].key == value) return setting->resources[index].words;
    }
    return 0;
}

/* Word `word` of that record; 0 when the setting holds no such value. */
static unsigned int setting_value_word(const struct menu_table *setting, unsigned int value,
                                       unsigned int word)
{
    const unsigned int *record = setting_value_record(setting, value);
    return record ? record[word] : 0;
}

/* 1 when `value` is the key of one of the setting's own rows (a value list, read to its end key). */
static int setting_lists(const struct menu_table *setting, unsigned int value)
{
    unsigned int index;
    if (!setting || !setting->rows) return 0;
    for (index = 0; index < FOCALIZED_XPP_VALUE_ROWS; ++index) {
        if ((unsigned int)setting->rows[index].key == ROW_END) break;
        if ((unsigned int)setting->rows[index].key == value) return 1;
    }
    return 0;
}

/* The record of `value` in a list one of the setting's rows opens: FILM SIMULATION, still and movie, lists ACROS
 * and MONOCHROME as rows with no word of their own, each opening its filters, and the setting holds the filter's
 * key. Stock's own list answers the opening row for such a value, which captions nothing. Both lists are of the
 * body's live picker kind on every X-Processor 4 body read (X-T3 5.11, X-T4 2.12, X-E4 2.01, X-S10 3.11). The
 * shape is not theirs alone: key 1 of settings 0x40a and 0x40b opens a list on the X-S10 as well. 0 when the
 * setting's own rows hold the value or no such list does. */
static const unsigned int *group_value_record(const struct Focalized_XppMenuModel *model,
                                              const struct menu_table *setting, unsigned int value)
{
    unsigned int index;
    if (!model->live_picker || !setting->rows || !model->live_picker(setting) || setting_lists(setting, value))
        return 0;
    for (index = 0; index < FOCALIZED_XPP_VALUE_ROWS; ++index) {
        const struct menu_table *group;
        const unsigned int *record;
        if ((unsigned int)setting->rows[index].key == ROW_END) break;
        group = Focalized_xppRowChild(setting, index);
        if (group && model->live_picker(group) && (record = setting_value_record(group, value))) return record;
    }
    return 0;
}

static void row_value(const struct Focalized_XppMenuModel *model, unsigned int key,
                      const struct menu_table *list, unsigned int slot, const struct menu_table *setting,
                      struct Focal_Row *out)
{
    unsigned int property = setting->property;
    char text[FOCAL_TEXT_BYTES];
    const unsigned int *record;
    unsigned int value, resource;
    /* Asked before the value: it brings a catalog's count up to date, and a value past that count reads as the first. */
    const unsigned int mod_values = xpp_menu_property_values(property);
    value = Focalized_xppSlotShownKey(model, list, property, slot);
    if (mod_values) {
        resource = xpp_menu_property_caption(property);     /* a catalog with no current choice */
        if ((resource && model->text(resource, text, sizeof text)) ||
            Focalized_xppModValueText(property, value, text, sizeof text))
            Focal_textSet(&out->value, text);
        return;
    }
    record = group_value_record(model, setting, value);
    if (record) {
        if (record[model->value_word] && model->text(record[model->value_word], text, sizeof text))
            Focal_textSet(&out->value, text);
        return;
    }
    if (Focalized_xppModValueText(property, value, text, sizeof text)) {
        Focal_textSet(&out->value, text);
        return;
    }
    /* A stored value that is no key of the setting's rows (an ISO AUTO profile's stored code, which
     * the search below would caption as another setting's value): the row stock's own list shows.
     * Stock's answer is for the button its open-row byte names, so a row of a shared property is
     * asked with the byte naming the row's button. */
    if (setting->rows && !setting_lists(setting, value)) {
        unsigned char button, was = 0;
        volatile unsigned char *byte = Focalized_xppSlotByte(model, list, property, slot, &button);
        unsigned int listed;
        if (byte) {
            was = *byte;
            *byte = button;
        }
        listed = Focalized_xppListedKey(setting->index, property);
        if (byte) *byte = was;
        if (setting_lists(setting, listed)) value = listed;
    }
    resource = menu_value_resource(key, property, value, model->value_word);
    if (!resource && (record = setting_value_record(setting, value))) {
        resource = record[model->value_word];
        /* A position of a scale has no caption: its text is the scale word, as its choice's (choices.c). */
        if (!resource && model->scale_word && record[model->description_word] &&
                !(model->icon_word && record[model->icon_word]))
            resource = record[model->scale_word];
    }
    if (resource && model->text(resource, text, sizeof text))
        Focal_textSet(&out->value, text);
}

unsigned int Focalized_xppMenuTabShownKey(const struct Focalized_XppMenuModel *model, unsigned int tab,
                                          unsigned int property)
{
    const struct menu_table *table = tab_table(model, tab);
    unsigned int value = Focalized_xppShownKey(property), index;
    if (!table) return value;
    for (index = 0; index < model->max_rows; ++index) {
        const struct menu_table *setting;
        if ((unsigned int)table->rows[index].key == ROW_END) break;
        setting = Focalized_xppRowChild(table, index);
        if (!setting || setting->property != property) continue;
        if (setting->rows && !setting_lists(setting, value)) {
            unsigned int listed = Focalized_xppListedKey(setting->index, property);
            if (setting_lists(setting, listed)) value = listed;
        }
        break;
    }
    return value;
}

unsigned int Focalized_xppMenuTabGroupWord(const struct Focalized_XppMenuModel *model, unsigned int tab,
                                           unsigned int property, unsigned int value, unsigned int word)
{
    const struct menu_table *table = tab_table(model, tab);
    unsigned int index;
    for (index = 0; table && index < model->max_rows; ++index) {
        const struct menu_table *setting;
        const unsigned int *record;
        if ((unsigned int)table->rows[index].key == ROW_END) break;
        setting = Focalized_xppRowChild(table, index);
        if (!setting || setting->property != property) continue;
        record = group_value_record(model, setting, value);
        return record ? record[word] : 0;
    }
    return 0;
}

/* The current-value caption of a page row whose child carries it (xpp_menu_property_page). */
static void page_caption(const struct Focalized_XppMenuModel *model, const struct menu_table *caption,
                         struct Focal_Row *out)
{
    char text[FOCAL_TEXT_BYTES];
    unsigned int resource = xpp_menu_property_caption(caption->property);
    if (resource && model->text(resource, text, sizeof text))
        Focal_textSet(&out->value, text);
}

/* A field group of three single digits (MOUNT ADAPTOR's focal length) shows its number and "mm",
 * as stock's LENS rows do: the digits are the fields' current values. */
static int group_fields(const struct Focalized_XppMenuModel *model, const struct menu_table *group,
                        struct Focalized_XppFields *out);
static void row_focal_value(const struct Focalized_XppMenuModel *model, const struct menu_table *group,
                            struct Focal_Row *out)
{
    struct Focalized_XppFields fields;
    char text[FOCAL_TEXT_BYTES], number[8];
    unsigned int field, length = 0;
    if (!model->opens_page || !model->opens_page(group) || !group_fields(model, group, &fields) ||
        fields.count != 3)
        return;
    for (field = 0; field < 3; ++field) {
        int rank = Focalized_xppFieldRank(&fields.field[field], Focalized_xppShownKey(fields.field[field].property));
        if (rank < 0 || !Focalized_xppFieldText(model, &fields.field[field], (unsigned int)rank, text, sizeof text) ||
            text[0] < '0' || text[0] > '9' || text[1])
            return;
        if (length || text[0] != '0' || field == 2) number[length++] = text[0];
    }
    number[length++] = 'm';
    number[length++] = 'm';
    number[length] = 0;
    Focal_textSet(&out->value, number);
}

int Focalized_xppMenuRow(const struct Focalized_XppMenuModel *model, unsigned int tab,
                         unsigned int row, struct Focal_Row *out)
{
    struct menu_table *table = tab_table(model, tab);
    const struct menu_table *child;
    char text[FOCAL_TEXT_BYTES];
    unsigned int key = Focalized_xppMenuTabKey(model, tab), resource, raw;
    if (!table || !out) return 0;
    raw = Focalized_xppRawRow(model, table, row);
    if (raw == UINT_MAX) return 0;
    memset(out, 0, sizeof *out);
    resource = menu_row_resource(key, raw, model->caption_word);
    if (!resource || !model->text(resource, text, sizeof text)) return 0;
    Focal_textSet(&out->label, text);
    child = Focalized_xppRowChild(table, raw);
    out->opens = child != 0;
    out->disabled = model->row_disabled &&
        model->row_disabled(table->property, (unsigned int)table->rows[raw].key);
    if (child != (const struct menu_table *)table->rows[raw].child) /* a page with a caption */
        page_caption(model, (const struct menu_table *)table->rows[raw].child, out);
    else if (child && child->property && child->property != model->group_property &&
            !has_nested_settings(model, child))
        row_value(model, key, table, (unsigned int)table->rows[raw].key, child, out);
    else if (child)
        row_focal_value(model, child, out);
    return 1;
}

unsigned int Focalized_xppMenuRowProperty(const struct Focalized_XppMenuModel *model,
                                          unsigned int tab, unsigned int row)
{
    struct menu_table *table = tab_table(model, tab);
    const struct menu_table *child;
    unsigned int raw = Focalized_xppRawRow(model, table, row);
    if (raw == UINT_MAX) return 0;
    child = Focalized_xppRowChild(table, raw);
    return child && child->property != model->group_property && !(model->page_of_pages && has_nested_settings(model, child)) ?
        child->property : 0;
}

unsigned int Focalized_xppMenuRowKey(const struct Focalized_XppMenuModel *model,
                                     unsigned int tab, unsigned int row)
{
    const struct menu_table *table = tab_table(model, tab);
    unsigned int raw = Focalized_xppRawRow(model, table, row);
    return raw != UINT_MAX ? (unsigned int)table->rows[raw].key : UINT_MAX;
}

/* The table of the list `path` names below tab `tab`: each step takes row `path[i]`'s child. */
static const struct menu_table *list_table(const struct Focalized_XppMenuModel *model,
                                           unsigned int tab, const unsigned char *path,
                                           unsigned int depth)
{
    const struct menu_table *table = tab_table(model, tab);
    unsigned int level, raw;
    for (level = 0; table && level < depth; ++level) {
        raw = Focalized_xppRawRow(model, table, path[level]);
        if (raw == UINT_MAX) return 0;
        table = Focalized_xppRowChild(table, raw);
        if (table && (!table->rows || !table->resources)) return 0;
    }
    return table;
}

unsigned int Focalized_xppMenuListCount(const struct Focalized_XppMenuModel *model,
                                        unsigned int tab, const unsigned char *path,
                                        unsigned int depth)
{
    const struct menu_table *table = list_table(model, tab, path, depth);
    return table ? shown_rows(model, table) : 0;
}

/* 1 when `text` ends with a non-empty `tail` (a caption keeps its icon glyph in front). */
static int ends_with(const char *text, const char *tail)
{
    unsigned int text_length = (unsigned int)strlen(text), tail_length = (unsigned int)strlen(tail);
    return tail_length && tail_length <= text_length &&
        !memcmp(text + text_length - tail_length, tail, tail_length);
}

/* The setting of raw row `raw` when it is a check box (see Focalized_xppMenuToggle), else 0. */
static const struct menu_table *toggle_setting(const struct Focalized_XppMenuModel *model,
                                               const struct menu_table *table, unsigned int raw)
{
    const struct menu_table *setting;
    unsigned int index;
    if (!table || !table->rows || raw == UINT_MAX || !model->opens_page) return 0;
    setting = Focalized_xppRowChild(table, raw);
    if (!setting || !setting->property || setting->property == model->group_property ||
        !model->opens_page(setting) || xpp_menu_property_values(setting->property) ||
        !setting->rows || !setting->resources)
        return 0;
    if ((unsigned int)setting->rows[0].key != 0 || (unsigned int)setting->rows[1].key != 1 ||
        (unsigned int)setting->rows[2].key != ROW_END)
        return 0;
    for (index = 0; index < 2; ++index) {
        const unsigned int *words = setting->resources[index].words;
        if (words[model->value_word] || (model->icon_word && words[model->icon_word])) return 0;
    }
    return setting;
}

/* A check box stock refuses either way is dimmed, so OK on it is ignored as stock ignores it. */
static int toggle_refused(const struct Focalized_XppMenuModel *model, const struct menu_table *table,
                          unsigned int raw)
{
    const struct menu_table *setting = toggle_setting(model, table, raw);
    return setting && Focalized_xppToggleRefused(setting->property);
}

static int table_fields(const struct Focalized_XppMenuModel *model, const struct menu_table *group,
                        struct Focalized_XppFields *out);
/* The name of row `raw` of a list whose rows are fields (struct Focalized_XppFields), 0 for any other row. */
static unsigned int field_name(const struct Focalized_XppMenuModel *model, const struct menu_table *table,
                               unsigned int raw)
{
    struct Focalized_XppFields fields;
    return table_fields(model, table, &fields) && raw < fields.count ? fields.field[raw].name : 0;
}

int Focalized_xppMenuListRow(const struct Focalized_XppMenuModel *model, unsigned int tab,
                             const unsigned char *path, unsigned int depth, unsigned int row,
                             struct Focal_Row *out)
{
    const struct menu_table *table, *child;
    char text[FOCAL_TEXT_BYTES];
    unsigned int resource, raw;
    if (!depth) return Focalized_xppMenuRow(model, tab, row, out);
    table = list_table(model, tab, path, depth);
    if (!table || !out || row >= Focalized_xppMenuListCount(model, tab, path, depth)) return 0;
    raw = Focalized_xppRawRow(model, table, row);
    memset(out, 0, sizeof *out);
    resource = table->resources[raw].words[model->group_caption_word ?
                                           model->group_caption_word : model->caption_word];
    if (!resource) resource = field_name(model, table, raw);
    if (!resource || !model->text(resource, text, sizeof text)) return 0;
    Focal_textSet(&out->label, text);
    child = Focalized_xppRowChild(table, raw);
    out->opens = child != 0;
    out->disabled = model->row_disabled &&
        model->row_disabled(table->property, (unsigned int)table->rows[raw].key);
    if (!out->disabled && toggle_refused(model, table, raw)) out->disabled = 1;
    if (child != (const struct menu_table *)table->rows[raw].child) /* a page with a caption */
        page_caption(model, (const struct menu_table *)table->rows[raw].child, out);
    else if (child && child->property && child->property != model->group_property &&
        !has_nested_settings(model, child)) {
        row_value(model, Focalized_xppMenuTabKey(model, tab), table, (unsigned int)table->rows[raw].key, child,
                  out);
        /* A group row's stock value lookup answers its own caption when the setting has no
         * caption of its own (AREA SETTING); the row shows no value then. A mod's value is its
         * declared label, which may equal the row's (a dial notch "+1" set to +1). */
        if (!xpp_menu_property_values(child->property) && ends_with(out->label.utf8, out->value.utf8))
            out->value.utf8[0] = 0;
    } else if (child)
        row_focal_value(model, child, out);
    return 1;
}

/* The check box setting row `row` of the list opens, or 0 when the row is not a check box. */
static const struct menu_table *check_box_setting(const struct Focalized_XppMenuModel *model, unsigned int tab,
                                                   const unsigned char *path, unsigned int depth,
                                                   unsigned int row)
{
    const struct menu_table *table = depth ? list_table(model, tab, path, depth) : tab_table(model, tab);
    return table ? toggle_setting(model, table, Focalized_xppRawRow(model, table, row)) : 0;
}

/* The key a check box holds. On a body that names FOCAL_XT3_MENU_CHECK_BOX_LISTED it is the row stock's own
 * list holds for the setting (menu_shown_value), which is the stored value. The getter of a box can answer a
 * forced value instead: X-S10 3.11 DISP. CUSTOM SETTING's MIC LEVEL reads key 1 (not shown) in a still mode
 * whatever is stored, so the box drew empty while stock's list held it ticked. */
static unsigned int check_box_key(const struct menu_table *setting)
{
#ifdef FOCAL_XT3_MENU_CHECK_BOX_LISTED
    unsigned int listed = Focalized_xppListedKey(setting->index, setting->property);
    if (listed == FOCALIZED_XPP_CHECK_BOX_KEY_ON || listed == FOCALIZED_XPP_CHECK_BOX_KEY_OFF) return listed;
#endif
    return Focalized_xppShownKey(setting->property);
}

int Focalized_xppMenuToggle(const struct Focalized_XppMenuModel *model, unsigned int tab,
                            const unsigned char *path, unsigned int depth, unsigned int row,
                            unsigned int *property, unsigned int *checked)
{
    const struct menu_table *setting = check_box_setting(model, tab, path, depth, row);
    if (!setting) return 0;
    *property = setting->property;
    *checked = check_box_key(setting) == FOCALIZED_XPP_CHECK_BOX_KEY_ON;
    return 1;
}

int Focalized_xppMenuToggleApply(const struct Focalized_XppMenuModel *model, unsigned int tab,
                                 const unsigned char *path, unsigned int depth, unsigned int row)
{
    const struct menu_table *setting = check_box_setting(model, tab, path, depth, row);
    unsigned int key;
    if (!setting) return 0;
    key = check_box_key(setting) == FOCALIZED_XPP_CHECK_BOX_KEY_ON ? FOCALIZED_XPP_CHECK_BOX_KEY_OFF :
                                                                    FOCALIZED_XPP_CHECK_BOX_KEY_ON;
#ifdef FOCAL_XT3_MENU_CHECK_BOX_LISTED
    /* The apply is read back by the getter or by the same list row the box is drawn from: with the getter
     * alone a forced answer made the apply write the forced key over the one just stored. */
    return Focalized_xppTableKeyApply(setting->index, setting->property, key);
#else
    return Focalized_xppKeyApply(setting->property, key);
#endif
}

unsigned int Focalized_xppMenuListProperty(const struct Focalized_XppMenuModel *model,
                                           unsigned int tab, const unsigned char *path,
                                           unsigned int depth, unsigned int row)
{
    const struct menu_table *table, *child;
    if (!depth) return Focalized_xppMenuRowProperty(model, tab, row);
    table = list_table(model, tab, path, depth);
    if (!table || row >= Focalized_xppMenuListCount(model, tab, path, depth)) return 0;
    child = Focalized_xppRowChild(table, Focalized_xppRawRow(model, table, row));
    return child && child->property != model->group_property && !(model->page_of_pages && has_nested_settings(model, child)) ?
        child->property : 0;
}

/* The property of a row's setting even when the setting opens a page of settings: such a page
 * (ISO AUTO SETTING, MF ASSIST) still has a current value that stock's row draws. 0 for a group. */
unsigned int Focalized_xppMenuListValueProperty(const struct Focalized_XppMenuModel *model,
                                                unsigned int tab, const unsigned char *path,
                                                unsigned int depth, unsigned int row)
{
    const struct menu_table *table, *child;
    if (!depth) {
        table = tab_table(model, tab);
        if (!table || row >= Focalized_xppMenuRowCount(model, tab)) return 0;
    } else {
        table = list_table(model, tab, path, depth);
        if (!table || row >= Focalized_xppMenuListCount(model, tab, path, depth)) return 0;
    }
    child = Focalized_xppRowChild(table, Focalized_xppRawRow(model, table, row));
    return child && child->property != model->group_property ? child->property : 0;
}

int Focalized_xppMenuPagePicker(const struct Focalized_XppMenuModel *model, unsigned int tab,
                                const unsigned char *path, unsigned int depth, unsigned int row)
{
    return model->page_picker_property &&
        Focalized_xppMenuListValueProperty(model, tab, path, depth, row) == model->page_picker_property;
}

int Focalized_xppMenuValueEditor(const struct Focalized_XppMenuModel *model, unsigned int tab,
                                 const unsigned char *path, unsigned int depth, unsigned int row)
{
    const struct menu_table *table, *child;
    if (!model->editor_property) return 0;
    if (!depth) {
        table = tab_table(model, tab);
        if (!table || row >= Focalized_xppMenuRowCount(model, tab)) return 0;
    } else {
        table = list_table(model, tab, path, depth);
        if (!table || row >= Focalized_xppMenuListCount(model, tab, path, depth)) return 0;
    }
    child = Focalized_xppRowChild(table, Focalized_xppRawRow(model, table, row));
    return child && child->property == model->editor_property;
}

unsigned int Focalized_xppMenuListValueWord(const struct Focalized_XppMenuModel *model,
                                            unsigned int tab, const unsigned char *path,
                                            unsigned int depth, unsigned int row, unsigned int word)
{
    const struct menu_table *table, *child;
    const unsigned int *record;
    unsigned int value;
    if (!depth) {
        table = tab_table(model, tab);
        if (!table || row >= Focalized_xppMenuRowCount(model, tab)) return 0;
    } else {
        table = list_table(model, tab, path, depth);
        if (!table || row >= Focalized_xppMenuListCount(model, tab, path, depth)) return 0;
    }
    child = Focalized_xppRowChild(table, Focalized_xppRawRow(model, table, row));
    if (!child || child->property == model->group_property) return 0;
    value = Focalized_xppSlotShownKey(model, table, child->property,
                                      (unsigned int)table->rows[Focalized_xppRawRow(model, table, row)].key);
    record = group_value_record(model, child, value);
    return record ? record[word] : setting_value_word(child, value, word);
}

/* The fields of a table whose rows are all fields: no row captioned, each opening a list of plain values. */
static int table_fields(const struct Focalized_XppMenuModel *model, const struct menu_table *group,
                        struct Focalized_XppFields *out)
{
    unsigned int index, titles = 1;
    if (!group || !group->rows || !group->resources || group->property == model->group_property) return 0;
    out->count = 0;
    for (index = 0; index < model->max_rows; ++index) {
        const struct menu_table *field;
        unsigned int count;
        if ((unsigned int)group->rows[index].key == (unsigned int)ROW_END) break;
        /* A row with a caption is a setting of a page, not a field. */
        if (group->resources[index].words[model->group_caption_word ? model->group_caption_word :
                                          model->caption_word])
            return 0;
        field = Focalized_xppRowChild(group, index);
        if (!field || !field->rows || !field->resources || out->count >= FOCALIZED_XPP_MAX_FIELDS)
            return 0;
        for (count = 0; count < model->max_rows; ++count) {
            if ((unsigned int)field->rows[count].key == (unsigned int)ROW_END) break;
            if (field->rows[count].child) return 0;
        }
        if (!count) return 0;
        out->field[out->count].table = field;
        out->field[out->count].property = field->property;
        out->field[out->count].count = count;
        titles = titles && group->resources[index].words[model->title_word] &&
            (!index || group->resources[index].words[model->title_word] != group->resources[0].words[model->title_word]);
        ++out->count;
    }
    for (index = 0; index < out->count; ++index)
        out->field[index].name = titles && out->count > 1 ? group->resources[index].words[model->title_word] :
            model->description_word ? group->resources[index].words[model->description_word] : 0;
    return out->count != 0;
}

/* A field group: a table of fields that opens a page (the field editor's). */
static int group_fields(const struct Focalized_XppMenuModel *model, const struct menu_table *group,
                        struct Focalized_XppFields *out)
{
    return group && model->opens_page(group) && table_fields(model, group, out);
}

static int row_fields(const struct Focalized_XppMenuModel *model, unsigned int tab, const unsigned char *path,
                      unsigned int depth, unsigned int row, struct Focalized_XppFields *out, int any)
{
    const struct menu_table *table, *group;
    if (!model->opens_page) return 0;
    if (!depth) {
        table = tab_table(model, tab);
        if (!table || row >= Focalized_xppMenuRowCount(model, tab)) return 0;
    } else {
        table = list_table(model, tab, path, depth);
        if (!table || row >= Focalized_xppMenuListCount(model, tab, path, depth)) return 0;
    }
    group = Focalized_xppRowChild(table, Focalized_xppRawRow(model, table, row));
    return any ? table_fields(model, group, out) : group_fields(model, group, out);
}

int Focalized_xppMenuFieldGroup(const struct Focalized_XppMenuModel *model, unsigned int tab,
                                const unsigned char *path, unsigned int depth, unsigned int row,
                                struct Focalized_XppFields *out)
{
    return row_fields(model, tab, path, depth, row, out, 0);
}

int Focalized_xppMenuRowFields(const struct Focalized_XppMenuModel *model, unsigned int tab,
                               const unsigned char *path, unsigned int depth, unsigned int row,
                               struct Focalized_XppFields *out)
{
    return row_fields(model, tab, path, depth, row, out, 1);
}

unsigned int Focalized_xppFieldKey(const struct Focalized_XppField *field, unsigned int rank)
{
    const struct menu_table *table = (const struct menu_table *)field->table;
    unsigned int index, other;
    for (index = 0; index < field->count; ++index) {
        unsigned int smaller = 0, key = (unsigned int)table->rows[index].key;
        for (other = 0; other < field->count; ++other) smaller += (unsigned int)table->rows[other].key < key;
        if (smaller == rank) return key;
    }
    return 0;
}

int Focalized_xppFieldRank(const struct Focalized_XppField *field, unsigned int key)
{
    const struct menu_table *table = (const struct menu_table *)field->table;
    unsigned int index, smaller = 0;
    int found = 0;
    for (index = 0; index < field->count; ++index) {
        unsigned int other = (unsigned int)table->rows[index].key;
        smaller += other < key;
        found |= other == key;
    }
    return found ? (int)smaller : -1;
}

int Focalized_xppFieldText(const struct Focalized_XppMenuModel *model,
                           const struct Focalized_XppField *field, unsigned int rank, char *out,
                           unsigned int capacity)
{
    const struct menu_table *table = (const struct menu_table *)field->table;
    unsigned int key = Focalized_xppFieldKey(field, rank), index;
    for (index = 0; index < field->count; ++index)
        if ((unsigned int)table->rows[index].key == key)
            return model->text(table->resources[index].words[model->value_word], out, capacity);
    return 0;
}

unsigned int Focalized_xppFieldResource(const struct Focalized_XppMenuModel *model,
                                        const struct Focalized_XppField *field, unsigned int rank)
{
    const struct menu_table *table = (const struct menu_table *)field->table;
    unsigned int key = Focalized_xppFieldKey(field, rank), index;
    for (index = 0; index < field->count; ++index)
        if ((unsigned int)table->rows[index].key == key)
            return table->resources[index].words[model->value_word];
    return 0;
}
