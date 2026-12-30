#include "focal_xpp_menu_model.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_property.h"
#include "choices_apply.h"
#include <limits.h>
#include <string.h>

#define ROW_END (INT_MAX - 1) /* stock row-list end key */
/* Rows read from one stock list before its end key: above the longest value list a body builds
 * (the X-S10's Fn list, 71 stock functions and up to 64 lib/menu ones). */
#define MENU_TABLE_ROWS FOCALIZED_XPP_VALUE_ROWS
extern unsigned int menu_value_resource(unsigned int key, unsigned int property,
                                        unsigned int value, unsigned int field);
extern struct menu_table *menu_table_by_key(unsigned int key);
/* A stock list a mod filters (lib/menu-stock-choices' xpp_menu_stock_filter) is laid out around the
 * value it held at the last layout; stock lays it out again at its own menu checkpoint, which the
 * Focal page never reaches. The picker asks for the layout of the value held now before it reads
 * the rows, so a value another setting moved (SPORTS FINDER MODE's IMAGE SIZE) is listed. */
extern int xpp_menu_stock_relayout(unsigned int setting) __attribute__((weak));

/* lib/menu-stock-choices' checkpoint for a page outside stock's menu: a mod's extra choice that
 * changed since the last one is saved to the card. */
extern void xpp_menu_stock_kept(void) __attribute__((weak));

void Focalized_xppMenuKept(void)
{
    if (xpp_menu_stock_kept) xpp_menu_stock_kept();
}

unsigned int Focalized_xppStockKey(unsigned int property, unsigned int key)
{
    return like_key(property, key);
}

int Focalized_xppMenuChoiceText(const struct Focalized_XppMenuModel *model,
                                const struct Focalized_XppChoice *choice, char *out,
                                unsigned int capacity)
{
    /* A mod's choice has no stock resource: its label is the declaration's. */
    if (!choice->resource) return Focalized_xppModValueText(choice->property, choice->key, out, capacity);
    return model->text(choice->resource, out, capacity);
}

int Focalized_xppMenuChoiceDescription(const struct Focalized_XppMenuModel *model,
                                       const struct Focalized_XppChoice *choice, char *out,
                                       unsigned int capacity)
{
    out[0] = 0;
    return choice->description && model->text(choice->description, out, capacity);
}

int Focalized_xppModValueText(unsigned int property, unsigned int index, char *out,
                              unsigned int capacity)
{
    const char *label = xpp_menu_property_label(property, index);
    unsigned int length = 0;
    if (!label || !*label) return 0;
    while (label[length] && length + 1 < capacity) ++length;
    if (label[length]) return 0;
    memcpy(out, label, length);
    out[length] = 0;
    return 1;
}

void Focalized_xppChoicesBind(struct Focalized_XppChoices *choices,
                              struct Focalized_XppChoice *storage, unsigned int capacity)
{
    memset(storage, 0, capacity * sizeof *storage);
    memset(choices, 0, sizeof *choices);
    choices->capacity = capacity;
    choices->choice = storage;
}

/* Stock's caption search in a tab; a setting no tab lists (tab_key 0) has no answer there. */
static unsigned int value_resource(unsigned int tab_key, unsigned int property, unsigned int key,
                                   unsigned int word)
{
    return tab_key ? menu_value_resource(tab_key, property, key, word) : 0;
}

/* Stock's menucom answer (2 disables) is the only state that greys a row: the apply's own
 * setp_check_dependencies tests only decide whether stock issues a setparam, and level 3 of some
 * properties builds a state snapshot, so no list building or row state may call it. */
int Focalized_xppChoiceRefused(unsigned int property, unsigned int key)
{
    return menucom_request(property, Focalized_xppStockKey(property, key)) == MENUCOM_DISABLED;
}

/* Stock's availability table locks a check box in the present record mode when it lists the
 * property but allows fewer than both values (MIC LEVEL outside movie mode holds only checked). A
 * property the table does not list allows neither value and is not locked by it. */
static int toggle_table_locked(unsigned int property)
{
    int off = avail_is_allowed(input_record_mode, property, Focalized_xppStockKey(property, 0)) != 0;
    int on = avail_is_allowed(input_record_mode, property, Focalized_xppStockKey(property, 1)) != 0;
    return (off || on) && !(off && on);
}

int Focalized_xppToggleRefused(unsigned int property)
{
    return (Focalized_xppChoiceRefused(property, 0) && Focalized_xppChoiceRefused(property, 1)) ||
        toggle_table_locked(property);
}

static int add_choice(const struct Focalized_XppMenuModel *model, unsigned int tab_key,
                      struct Focalized_XppChoices *out, unsigned int key, unsigned int property,
                      unsigned int parent_key, const struct menu_table *group,
                      unsigned int group_row, const struct menu_table *own, unsigned int own_row)
{
    char text[FOCAL_TEXT_BYTES];
    struct Focalized_XppChoice *choice;
    unsigned int resource, description = 0, icon = 0, numbered;
    if (out->count >= out->capacity) return 0;
    /* A group's value reads its caption from the group table's own record: the (property, key)
     * search answers the first row of the setting for the keys of a nested table. */
    if (group && model->group_caption) {
        resource = group->resources[group_row].words[model->value_word];
        if (model->description_word) description = group->resources[group_row].words[model->description_word];
        if (model->icon_word) icon = group->resources[group_row].words[model->icon_word];
    } else {
        resource = value_resource(tab_key, out->property, key, model->value_word);
        if (model->description_word)
            description = value_resource(tab_key, out->property, key, model->description_word);
        if (model->icon_word) icon = value_resource(tab_key, out->property, key, model->icon_word);
    }
    /* A setting inside a page of a page is out of stock's (property, key) search: its own table's
     * record answers (ISO AUTO SETTING's DEFAULT SENSITIVITY). */
    if (!resource && own && own->resources) {
        resource = own->resources[own_row].words[model->value_word];
        if (model->description_word) description = own->resources[own_row].words[model->description_word];
        if (model->icon_word) icon = own->resources[own_row].words[model->icon_word];
    }
    if (!resource && model->icon_only_choices && icon) resource = icon;
    /* A value with no caption and no icon but a description is a position of a scale (AF-C CUSTOM
     * SETTING's TRACKING SENSITIVITY and AF SPEED). Its label is the number stock's own row draws
     * for it, the scale word of the record its description came from: the key is the list's
     * order, not that number. */
    numbered = !resource && model->scale_word && description;
    if (numbered)
        resource = group && model->group_caption ? group->resources[group_row].words[model->scale_word] :
                   own && own->resources ? own->resources[own_row].words[model->scale_word] :
                   menu_value_resource(tab_key, out->property, key, model->scale_word);
    if (!resource) return 0;
    if (!model->text(resource, text, sizeof text) &&
        !(model->icon_only_choices && ((model->icon_resource_first && resource >= model->icon_resource_first) || icon)))
        return 0;
    choice = &out->choice[out->count++];
    choice->key = key;
    choice->resource = resource;
    choice->description = description;
    choice->icon = icon;
    choice->numbered = (unsigned char)numbered;
    choice->property = property;
    choice->parent_key = parent_key;
    /* The popup's row state is stock's own answer, menucom_request (2 disables): the availability
     * table does not list every value stock offers (IMAGE QUALITY's RAW values), so it does not
     * gate the picker. */
    if (model->use_menucom) {
        choice->allowed = Focalized_xppRowState(property, Focalized_xppStockKey(property, key)) != MENUCOM_DISABLED &&
            (!parent_key || Focalized_xppRowState(out->property, parent_key) != MENUCOM_DISABLED);
        choice->availability = FOCALIZED_XPP_AVAILABILITY_UNGATED;
    } else {
        choice->allowed = avail_is_allowed(input_record_mode, property, Focalized_xppStockKey(property, key)) != 0 &&
            (!parent_key || avail_is_allowed(input_record_mode, out->property, parent_key) != 0);
    }
    out->allowed_count += choice->allowed != 0;
    return 1;
}

/* The choice stock holds: a direct value, or a child value under its parent row. */
static unsigned int current_choice(const struct Focalized_XppChoices *choices)
{
    unsigned int value = Focalized_xppShownKey(choices->property), index;
    for (index = 0; index < choices->count; ++index)
        if (!choices->choice[index].parent_key && choices->choice[index].key == value) return index;
    for (index = 0; index < choices->count; ++index) {
        const struct Focalized_XppChoice *choice = &choices->choice[index];
        if (choice->parent_key && (choice->key == value ||
                (choice->parent_key == value &&
                 Focalized_xppSettingGet(choice->property) == choice->key)))
            return index;
    }
    /* A setting whose own value names no parent row (EVF COLOR ADJUSTMENT holds one value per
     * parent row, in the parent rows' own properties): the first parent row's held child. */
    for (index = 0; index < choices->count; ++index) {
        const struct Focalized_XppChoice *choice = &choices->choice[index];
        if (choice->parent_key && choice->parent_key == choices->choice[0].parent_key &&
                Focalized_xppSettingGet(choice->property) == choice->key)
            return index;
    }
    /* A stored value that names none of the rows: the row stock's own list shows for it. */
    if (choices->table) {
        value = Focalized_xppListedKey(choices->table, choices->property);
        for (index = 0; index < choices->count; ++index)
            if (!choices->choice[index].parent_key && choices->choice[index].key == value) return index;
    }
    return choices->count;
}

/* A row a mod declares: its values and their labels are the declaration's own
 * (xpp_menu_property.h); the stock availability tables do not know its property, and its value
 * rows exist in the stock tables only while its popup is open. */
static int add_mod_choices(struct Focalized_XppChoices *out)
{
    unsigned int values = xpp_menu_property_values(out->property), index;
    char text[FOCAL_TEXT_BYTES];
    if (!values || values > out->capacity) return 0;
    for (index = 0; index < values; ++index) {
        struct Focalized_XppChoice *choice = &out->choice[out->count];
        if (!Focalized_xppModValueText(out->property, index, text, sizeof text)) return 0;
        choice->key = index;
        choice->resource = 0;
        choice->property = out->property;
        choice->allowed = xpp_menu_property_allowed(out->property, index) != 0;
        choice->keep_open = xpp_menu_property_keeps_open(out->property, index) != 0;
        out->allowed_count += choice->allowed != 0;
        ++out->count;
    }
    out->mod = 1;
    return out->allowed_count != 0;
}

/* The choices of the setting `setting`, a row of tab `tab_key` (0: of no tab). */
static int setting_choices(const struct Focalized_XppMenuModel *model, unsigned int tab_key,
                           const struct menu_table *setting, struct Focalized_XppChoices *out)
{
    unsigned int index;
    out->property = setting->property;
    out->table = setting->index;
    out->live = model->live_picker && model->live_picker(setting) != 0;
    if (xpp_menu_property_values(out->property)) {
        if (!add_mod_choices(out)) return 0;
        /* A list no value of which is in use (RECIPES before a recipe is applied, or on another page than the
         * recipe in use) has no current choice, so MENU/OK on the first row, where the picker opens, applies it. */
        const int current = xpp_menu_property_current(out->property);
        out->current = current >= 0 && (unsigned int)current < out->count ? (unsigned int)current : out->count;
        return 1;
    }
    if (xpp_menu_stock_relayout) (void)xpp_menu_stock_relayout(out->property);
    if (!setting->rows) return 0;
    for (index = 0; index < MENU_TABLE_ROWS; ++index) {
        unsigned int key = setting->rows[index].key;
        const struct menu_table *child;
        if (key == ROW_END) break;
        /* A value stock's list builder counts out (its row state is the body's hidden answer: ISO's
         * AUTO row outside the AUTO mode-dial position) is not offered. */
        if (model->row_hidden && model->row_hidden(out->property, key)) continue;
        if (model->page_picker_property && out->property == model->page_picker_property) {
            if (!add_choice(model, tab_key, out, key, out->property, 0, setting, index, 0, 0)) return 0;
            continue;
        }
        child = Focalized_xppRowChild(setting, index);
        if (child && child->rows &&
                !value_resource(tab_key, out->property, key, model->value_word)) {
            unsigned int child_row;
            for (child_row = 0; child_row < MENU_TABLE_ROWS; ++child_row) {
                unsigned int child_key = child->rows[child_row].key;
                if (child_key == ROW_END) break;
                if (!add_choice(model, tab_key, out, child_key, child->property, key, child, child_row, 0, 0)) return 0;
            }
        } else if (!add_choice(model, tab_key, out, key, out->property, 0, 0, 0, setting, index)) {
            return 0;
        }
    }
    if (index == MENU_TABLE_ROWS || !out->count || !out->allowed_count) return 0;
    /* A setting that holds none of its values (SELECT CUSTOM SETTING before one is recalled)
     * still lists them: current stays count, which no choice is. */
    out->current = current_choice(out);
    return model->unheld_picker || out->current < out->count;
}

int Focalized_xppMenuChoices(const struct Focalized_XppMenuModel *model, unsigned int tab,
                             const unsigned char *path, unsigned int depth, unsigned int row,
                             struct Focalized_XppChoices *out)
{
    unsigned int tab_key = Focalized_xppMenuTabKey(model, tab), level;
    const struct menu_table *table, *setting;
    Focalized_xppChoicesBind(out, out->choice, out->capacity);
    if (!tab_key) return 0;
    table = menu_table_by_key(tab_key);
    for (level = 0; table && level < depth; ++level) {
        unsigned int at = table->rows ? Focalized_xppRawRow(model, table, path[level]) : UINT_MAX;
        if (at >= MENU_TABLE_ROWS) return 0;
        table = Focalized_xppRowChild(table, at);
    }
    if (!table || !table->rows) return 0;
    row = Focalized_xppRawRow(model, table, row);
    if (row >= MENU_TABLE_ROWS) return 0;
    setting = Focalized_xppRowChild(table, row);
    if (!setting || !setting->property || setting->property == model->group_property)
        return 0;
    /* A row of a shared slot property (an Fn button, an L1 to R4 slot) is listed as stock's own list
     * lists it, with stock's open-row byte naming the row's button: the held value and the values
     * the button may take are that button's. The byte is put back after. */
    out->slot_byte = Focalized_xppSlotByte(model, table, setting->property,
                                           (unsigned int)table->rows[row].key, &out->slot_button);
    if (out->slot_byte) {
        unsigned char was = *out->slot_byte;
        int listed;
        out->slot = (unsigned int)table->rows[row].key;
        *out->slot_byte = out->slot_button;
        Focalized_xppRowStatesForget();
        listed = setting_choices(model, tab_key, setting, out);
        *out->slot_byte = was;
        Focalized_xppRowStatesForget();
        return listed;
    }
    return setting_choices(model, tab_key, setting, out);
}

int Focalized_xppHiddenChoices(const struct Focalized_XppMenuModel *model, unsigned int property,
                               struct Focalized_XppChoices *out)
{
    const struct menu_table *setting = xpp_menu_hidden_setting(property);
    Focalized_xppChoicesBind(out, out->choice, out->capacity);
    /* No tab lists the row, so its captions are the setting table's own records. */
    return setting && setting_choices(model, 0, setting, out);
}

unsigned int Focalized_xppChoicesHeld(const struct Focalized_XppChoices *choices)
{
    unsigned char was;
    unsigned int held;
    if (!choices->slot_byte) return Focalized_xppSettingGet(choices->property);
    was = *choices->slot_byte;
    *choices->slot_byte = choices->slot_button;
    held = Focalized_xppSettingGet(choices->property);
    *choices->slot_byte = was;
    return held;
}

int Focalized_xppFieldApply(const struct Focalized_XppField *field, unsigned int rank)
{
    return Focalized_xppKeyApply(field->property, Focalized_xppFieldKey(field, rank));
}

int Focalized_xppKeyApply(unsigned int property, unsigned int key)
{
    return Focalized_xppTableKeyApply(0, property, key);
}

int Focalized_xppTableKeyApply(unsigned int table, unsigned int property, unsigned int key)
{
    struct Focalized_XppChoices one;
    struct Focalized_XppChoice row;
    Focalized_xppChoicesBind(&one, &row, 1);
    one.property = property;
    one.table = table;
    one.count = one.allowed_count = 1;
    one.choice[0].key = key;
    one.choice[0].property = property;
    one.choice[0].allowed = 1;
    one.choice[0].availability = FOCALIZED_XPP_AVAILABILITY_UNGATED;
    return Focalized_xppMenuApplyChoice(&one, 0);
}
