/* The recipe editor's rows and their stores (fm_recipe_editor.h). */
#include "fm_recipe_editor.h"
#include "fm_menu.h"

#include <string.h>

/* Custom settings are linked with the mods that own them: without any, the
 * editor has stock rows only. */
#pragma weak FM_CustomSetting_owner
#pragma weak FM_CustomSetting_controlled
#pragma weak FM_CustomSetting_current
#pragma weak FM_CustomSetting_apply
#pragma weak FM_CustomSettings_snapshot
#pragma weak FM_CustomSettings_restore
#define CUSTOM_SETTINGS_LINKED (FM_CustomSetting_controlled != 0)

static int menu_target(const struct FM_MenuNode *listed, struct FM_MenuNode *target)
{
    if (listed->kind != FM_MenuKind_LINK) {
        *target = *listed;
        return 1;
    }
    return listed->target != FM_MENU_NONE &&
        FM_Menu_getNode(listed->target, target) == FM_Result_DONE;
}

static int named_action(FM_ActionId action, const char *name)
{
    const char *action_name = action == FM_ACTION_NONE ? 0 : FM_Action_name(action);
    return action_name && name && !strcmp(action_name, name);
}

static int custom_value_index(FM_ActionId action)
{
    const char *name = action == FM_ACTION_NONE ? 0 : FM_Action_name(action);
    unsigned int setting;

    if (!name || !CUSTOM_SETTINGS_LINKED) return -1;
    for (setting = 0; setting < FM_CUSTOM_SETTINGS; ++setting) {
        const struct FM_CustomSetting *owner = FM_CustomSetting_owner(setting);
        const struct fm_custom_setting_format *format = &fm_custom_setting_formats[setting];
        unsigned int offset;
        if (!owner || !owner->values || !FM_CustomSetting_controlled(setting)) continue;
        for (offset = 0; offset < format->count; ++offset) {
            const struct FM_CustomValue *value = &owner->values[offset];
            if (value->action && !strcmp(value->action, name))
                return (int)format->first + (int)offset;
        }
    }
    return -1;
}

static int action_is_carried(FM_ActionId action)
{
    const uint16_t number = (uint16_t)FM_Id_number(action);
    if (action == FM_ACTION_NONE) return 0;
    if (number >= FM_ID_MOD_FIRST && number <= FM_ID_MOD_LAST)
        return custom_value_index(action) >= 0;
    return number >= FM_ID_ANCHOR_FIRST && number <= FM_ID_STOCK_MENU_LAST;
}

/* Stock asks this while describing a menu row. Read one child at a time on
 * that task's stack. Only the editor's top-level list resolves links and
 * searches a linked page's contents. */
static int menu_has_action(const struct FM_MenuNode *page, const char *name, int follow)
{
    int count = 0, found = 0;
    for (int index = 0; index < page->child_count; ++index) {
        struct FM_MenuNode row;
        const FM_MenuId id = FM_Menu_getChildId(page->id, index);
        if (id == FM_MENU_NONE) continue;
        if (++count > FM_RECIPE_EDITOR_ROWS || FM_Menu_getNode(id, &row) != FM_Result_DONE)
            return 0;
        if (found || row.status != FM_MenuStatus_ENABLED) continue;
        if (follow && row.kind == FM_MenuKind_LINK &&
            (row.target == FM_MENU_NONE || FM_Menu_getNode(row.target, &row) != FM_Result_DONE ||
             row.status != FM_MenuStatus_ENABLED)) continue;
        if (row.kind == FM_MenuKind_VALUE)
            found = named_action(row.action, name) && action_is_carried(row.action);
        else if (follow && row.kind == FM_MenuKind_PAGE)
            found = menu_has_action(&row, name, 0);
    }
    return found;
}

int FM_RecipeEditor_hasAction(FM_MenuId rows_page, const char *name)
{
    struct FM_MenuNode page;
    return name && rows_page != FM_MENU_NONE && FM_Menu_getNode(rows_page, &page) == FM_Result_DONE &&
        menu_has_action(&page, name, 1);
}

int FM_RecipeEditor_valueForAction(FM_ActionId action)
{
    return custom_value_index(action);
}

/* `text` into `out`, cut to `size` bytes with its terminator. */
static void copy_text(char *out, const char *text, unsigned int size)
{
    unsigned int at = 0;
    if (!size) return;
    while (text && text[at] && at + 1u < size) { out[at] = text[at]; ++at; }
    out[at] = 0;
}

/* ---- Stock settings ---------------------------------------------------- */

static void host_text(const struct FM_RecipeEditor *editor, const struct FM_Text *text,
                      char *out, unsigned int size)
{
    if (!size) return;
    out[0] = 0;
    if (text->resource == FM_TEXT_EMPTY) return;
    if (text->resource && editor->host && editor->host->text) {
        editor->host->text(text, out, size);
    } else {
        copy_text(out, text->utf8, size);
    }
}

/* Strip the stock description and normalize its sign. Compare numeric
 * steps in tenths, which also preserves the half steps the tone mod adds. */
static int step_number(char *caption, int *value)
{
    char *digits = caption;
    while (*digits && !(*digits >= '0' && *digits <= '9')) ++digits;
    if (!*digits) return 0;
    const unsigned int prefix = (unsigned int)(digits - caption);
    char sign = prefix ? digits[-1] : 0;
    if (prefix >= 3 && !memcmp(digits - 3, "\xe2\x88\x92", 3)) sign = '-';
    char *end = digits;
    int magnitude = 0;
    while (*end >= '0' && *end <= '9') {
        magnitude = magnitude * 10 + *end - '0';
        ++end;
    }
    magnitude *= 10;
    if (end[0] == '.' && end[1] >= '0' && end[1] <= '9') {
        magnitude += end[1] - '0';
        do ++end; while (*end >= '0' && *end <= '9');
    }
    *value = sign == '-' ? -magnitude : magnitude;
    const unsigned int length = (unsigned int)(end - digits);
    const unsigned int signed_label = magnitude && (sign == '+' || sign == '-');
    memmove(caption + signed_label, digits, length);
    if (signed_label) caption[0] = sign;
    caption[length + signed_label] = 0;
    return 1;
}

static unsigned int action_index(const struct FM_RecipeRow *row, unsigned int index)
{
    return row->reverse ? row->count - 1u - index : index;
}

static int numeric_step_caption(const char *caption)
{
    const unsigned char *at = (const unsigned char *)caption;
    while (*at == ' ' || *at == '(') ++at;
    if (*at == '+' || *at == '-') ++at;
    else if (at[0] == 0xe2 && at[1] == 0x88 && at[2] == 0x92) at += 3;
    else if (at[0] == 0xc2 && at[1] == 0xb1) at += 2;
    while (*at == ' ') ++at;
    return *at >= '0' && *at <= '9';
}

static int stock_scale(const struct FM_RecipeEditor *editor, struct FM_RecipeRow *row,
                       int force)
{
    struct FM_ActionOption option;
    char caption[24];
    int first = 0, last = 0, values = 0, zero = -1, numeric = 1, i;
    for (i = 0; i < row->count; ++i) {
        int value;
        if (editor->host && editor->host->whole_step &&
            editor->host->whole_step(row->action, row->count, (unsigned int)i, &value)) {
            value *= 10;
            force = 1;
        } else {
            if (FM_Action_getOption(row->action, i, &option) != FM_Result_DONE) {
                numeric = 0;
                continue;
            }
            host_text(editor, &option.caption, caption, sizeof caption);
            if (!numeric_step_caption(caption) || !step_number(caption, &value)) {
                numeric = 0;
                continue;
            }
        }
        if (!values++) first = value;
        last = value;
        if (value == 0) zero = i;
    }
    if (!force && (!numeric || values != row->count)) return 0;
    row->kind = FM_RecipeRow_SCALE;
    row->reverse = values > 1 && first > last;
    row->zero = zero < 0 ? row->count / 2u : (uint16_t)action_index(row, (unsigned int)zero);
    return 1;
}

static int stock_row(struct FM_RecipeEditor *editor, const struct FM_MenuNode *node,
                     struct FM_RecipeRow *row)
{
    struct FM_Action action;
    if (node->kind != FM_MenuKind_VALUE || node->status != FM_MenuStatus_ENABLED ||
        node->action == FM_ACTION_NONE || FM_Action_get(node->action, &action) != FM_Result_DONE ||
        action.kind == FM_ActionKind_COMMAND || action.count <= 0)
        return 0;
    memset(row, 0, sizeof *row);
    row->source = FM_RecipeRow_ACTION;
    row->menu_node = node->id;
    row->action = node->action;
    row->count = (uint16_t)action.count;
    row->kind = FM_RecipeRow_CHOICES;
    row->icon = node->icon;
    if (action.kind == FM_ActionKind_TOGGLE)
        row->kind = FM_RecipeRow_SWITCH;
    else if (action.kind == FM_ActionKind_RANGE)
        (void)stock_scale(editor, row, 1);
    else
        (void)stock_scale(editor, row, 0);
    return 1;
}

int FM_RecipeEditor_option(const struct FM_RecipeRow *row, unsigned int position,
                           struct FM_ActionOption *option)
{
    return position < row->count &&
        FM_Action_getOption(row->action, (int)action_index(row, position), option) == FM_Result_DONE;
}

int FM_RecipeEditor_position(const struct FM_RecipeRow *row, uint32_t key)
{
    const int index = key == FM_ACTION_NONE ? -1 : FM_Action_optionIndex(row->action, key);
    return index >= 0 && index < row->count ? (int)action_index(row, (unsigned int)index) : -1;
}

static int stock_read(const struct FM_RecipeRow *row)
{
    struct FM_Action action;
    return FM_Action_get(row->action, &action) == FM_Result_DONE ?
        FM_RecipeEditor_position(row, action.current) : -1;
}

static int stock_set(const struct FM_RecipeRow *row, unsigned int value)
{
    struct FM_ActionOption option;
    return FM_RecipeEditor_option(row, value, &option) && option.allowed &&
        FM_Action_apply(row->action, option.key) == FM_Result_DONE;
}

/* ---- Custom settings --------------------------------------------------- */

static const struct FM_CustomValue *custom_value(const struct FM_RecipeRow *row)
{
    const struct FM_CustomSetting *owner = FM_CustomSetting_owner(row->setting);
    return owner && owner->values ?
        &owner->values[row->value - fm_custom_setting_formats[row->setting].first] : 0;
}

static const struct FM_CustomChoices *custom_choices(const struct FM_RecipeRow *row)
{
    if (fm_custom_value_formats[row->value].storage < FM_CUSTOM_WIDE_STORAGE) return 0;
    const struct FM_CustomSetting *owner = FM_CustomSetting_owner(row->setting);
    return owner ? owner->ratio_choices : 0;
}

static int custom_row(unsigned int value, FM_MenuId menu_node, FM_ActionId action,
                      struct FM_Icon icon, struct FM_RecipeRow *row)
{
    const struct fm_custom_value_format *format = &fm_custom_value_formats[value];
    const struct FM_CustomValue *carried;
    if (!CUSTOM_SETTINGS_LINKED || !FM_CustomSetting_controlled(format->setting)) return 0;
    memset(row, 0, sizeof *row);
    row->source = FM_RecipeRow_CUSTOM;
    row->setting = format->setting;
    row->value = (uint8_t)value;
    row->menu_node = menu_node;
    row->minimum = format->minimum;
    carried = custom_value(row);
    const struct FM_CustomChoices *choices = custom_choices(row);
    row->count = (uint16_t)(choices ? choices->count() :
        format->maximum - format->minimum + 1);
    row->action = action;
    row->icon = icon;
    if ((!carried || !carried->texts) && !choices) {
        row->kind = FM_RecipeRow_SCALE;
        row->zero = format->minimum < 0 ? (uint16_t)-format->minimum : 0;
    }
    return 1;
}

static int custom_read(const struct FM_RecipeRow *row)
{
    int values[FM_CUSTOM_SETTING_VALUES_MAX];
    const struct FM_CustomChoices *choices = custom_choices(row);
    (void)FM_CustomSetting_current(row->setting, values);
    int stored = values[row->value - fm_custom_setting_formats[row->setting].first];
    return choices ? choices->position(stored) : stored - row->minimum;
}

static int custom_set(const struct FM_RecipeRow *row, unsigned int value)
{
    int values[FM_CUSTOM_SETTING_VALUES_MAX];
    const struct FM_CustomChoices *choices = custom_choices(row);
    if (!FM_CustomSetting_current(row->setting, values)) {
        /* No carried form (GRAIN EFFECT's AUTO): start from the defaults. */
        const struct fm_custom_setting_format *format = &fm_custom_setting_formats[row->setting];
        unsigned int i;
        for (i = 0; i < format->count; ++i)
            values[i] = fm_custom_value_formats[format->first + i].initial;
    }
    values[row->value - fm_custom_setting_formats[row->setting].first] =
        choices ? choices->stored((int)value) : (int)value + row->minimum;
    return FM_CustomSetting_apply(row->setting, values, 0);
}

static unsigned int total(const struct FM_RecipeEditor *editor);

/* ---- Live camera store ------------------------------------------------- */

static int live_read(void *context, const struct FM_RecipeRow *row)
{
    (void)context;
    return row->source == FM_RecipeRow_ACTION ? stock_read(row) : custom_read(row);
}

static int live_write(void *context, const struct FM_RecipeRow *row, unsigned int value)
{
    (void)context;
    if (row->source == FM_RecipeRow_CUSTOM) return custom_set(row, value);
    return stock_set(row, value);
}

static void live_accept(struct FM_RecipeEditor *editor)
{
    unsigned int saved = 0, i;
    for (i = 0; i < editor->count; ++i) {
        const struct FM_RecipeRow *row = &editor->rows[i];
        int values[FM_CUSTOM_SETTING_VALUES_MAX];
        if (row->source != FM_RecipeRow_CUSTOM || (saved & (1u << row->setting))) continue;
        saved |= 1u << row->setting;
        if (FM_CustomSetting_current(row->setting, values))
            (void)FM_CustomSetting_apply(row->setting, values, 1);
    }
}

/* Every stock row that changed is owed its opened value. Custom settings are
 * the mod's own and go back at once. */
static void live_cancel(struct FM_RecipeEditor *editor)
{
    unsigned int i;
    for (i = 0; i < total(editor); ++i) {
        struct FM_RecipeRow *row = &editor->rows[i];
        row->owed = row->source == FM_RecipeRow_ACTION && row->current != row->opened;
        if (row->owed) row->wanted = row->opened;
    }
    if (CUSTOM_SETTINGS_LINKED) FM_CustomSettings_restore(&editor->opened_custom);
    FM_RecipeEditor_read(editor);
}

static void live_close(void *context, int keep)
{
    if (keep) live_accept(context);
    else live_cancel(context);
}

/* ---- The editor -------------------------------------------------------- */

/* The column's rows and WB SHIFT's two. */
static unsigned int total(const struct FM_RecipeEditor *editor)
{
    return editor->count + (editor->shift_of >= 0 ? 2u : 0u);
}

static void add(struct FM_RecipeEditor *editor, const struct FM_RecipeRow *row)
{
    if (editor->count < FM_RECIPE_EDITOR_ROWS) editor->rows[editor->count++] = *row;
}

static void add_value(struct FM_RecipeEditor *editor, const struct FM_MenuNode *node,
                      struct FM_Icon icon)
{
    struct FM_RecipeRow row;
    const int value = FM_RecipeEditor_valueForAction(node->action);
    int found;
    if (!action_is_carried(node->action)) return;
    found = value >= 0 ? custom_row((unsigned int)value, node->id, node->action, icon, &row)
                       : stock_row(editor, node, &row);
    if (found) add(editor, &row);
}

static void add_page_values(struct FM_RecipeEditor *editor, const struct FM_MenuNode *page)
{
    struct FM_MenuRow children[FM_RECIPE_EDITOR_ROWS];
    const int count = FM_Menu_getRows(page->id, children, FM_RECIPE_EDITOR_ROWS);
    unsigned int first = editor->count;
    int i;
    if (count < 0) return;
    for (i = 0; i < count && editor->count < FM_RECIPE_EDITOR_ROWS; ++i) {
        const struct FM_MenuNode *child = &children[i].node;
        struct FM_RecipeRow row;
        const int value = child->kind == FM_MenuKind_VALUE &&
            child->status == FM_MenuStatus_ENABLED ? FM_RecipeEditor_valueForAction(child->action) : -1;
        if (value < 0 || !custom_row((unsigned int)value, child->id, child->action, page->icon, &row))
            continue;
        row.continues = editor->count != first;
        add(editor, &row);
    }
}

/* WB SHIFT's red and blue go with WHITE BALANCE, when the body has both. */
static void add_shift(struct FM_RecipeEditor *editor)
{
    static const char *const names[2] = {"wb_tuning_r", "wb_tuning_b"};
    unsigned int i, white_balance = editor->count;
    for (i = 0; i < editor->count; ++i)
        if (editor->rows[i].source == FM_RecipeRow_ACTION &&
            named_action(editor->rows[i].action, "white_balance")) white_balance = i;
    if (white_balance == editor->count) return;
    for (i = 0; i < 2; ++i) {
        struct FM_MenuNode node = {.kind = FM_MenuKind_VALUE, .status = FM_MenuStatus_ENABLED,
                                   .action = FM_Action_find(names[i])};
        struct FM_RecipeRow *row = &editor->rows[editor->count + i];
        if (node.action == FM_ACTION_NONE || !stock_row(editor, &node, row)) return;
        if (row->kind != FM_RecipeRow_SCALE && !stock_scale(editor, row, 1)) return;
        row->menu_node = FM_MENU_NONE;
    }
    editor->shift_of = (int)white_balance;
}

void FM_RecipeEditor_open(struct FM_RecipeEditor *editor, const struct FM_RecipeEditorHost *host,
                          const struct FM_RecipeEditorStore *store)
{
    struct FM_MenuRow links[FM_RECIPE_EDITOR_ROWS];
    const int count = host && host->rows_page != FM_MENU_NONE ?
        FM_Menu_getRows(host->rows_page, links, FM_RECIPE_EDITOR_ROWS) : -1;
    unsigned int row;
    int i;
    memset(editor, 0, sizeof *editor);
    editor->shift_of = -1;
    editor->host = host;
    editor->store = store ? *store : (struct FM_RecipeEditorStore){
        .read = live_read, .write = live_write, .close = live_close, .context = editor,
    };
    for (i = 0; count >= 0 && i < count && editor->count < FM_RECIPE_EDITOR_ROWS; ++i) {
        struct FM_MenuNode target;
        if (links[i].node.status != FM_MenuStatus_ENABLED ||
            !menu_target(&links[i].node, &target) ||
            target.status != FM_MenuStatus_ENABLED) continue;
        if (target.kind == FM_MenuKind_VALUE) add_value(editor, &target, target.icon);
        else if (target.kind == FM_MenuKind_PAGE) add_page_values(editor, &target);
    }
    add_shift(editor);
    FM_RecipeEditor_read(editor);
    for (row = 0; row < total(editor); ++row)
        editor->rows[row].opened = editor->rows[row].wanted = editor->rows[row].current;
    if (!store && CUSTOM_SETTINGS_LINKED)
        FM_CustomSettings_snapshot(&editor->opened_custom, FM_CUSTOM_RECALL);
}

void FM_RecipeEditor_read(struct FM_RecipeEditor *editor)
{
    unsigned int i;
    for (i = 0; i < total(editor); ++i) {
        struct FM_RecipeRow *row = &editor->rows[i];
        const int position = editor->store.read(editor->store.context, row);
        if (position >= 0 && position < row->count) row->current = (uint16_t)position;
    }
}

static int ask(struct FM_RecipeEditor *editor, struct FM_RecipeRow *row, unsigned int value)
{
    int done = editor->store.write(editor->store.context, row, value);
    row->owed = !done;
    /* A white balance preset selects its own stored red and blue shifts.
     * Owners such as D RANGE PRIORITY can also change other rows. */
    if (done) FM_RecipeEditor_read(editor);
    return done;
}

int FM_RecipeEditor_set(struct FM_RecipeEditor *editor, unsigned int index, unsigned int value)
{
    struct FM_RecipeRow *row;
    if (index >= editor->count) return 0;
    row = &editor->rows[index];
    if (value >= row->count) return 0;
    row->wanted = (uint16_t)value;
    return ask(editor, row, value);
}

void FM_RecipeEditor_keep(struct FM_RecipeEditor *editor)
{
    unsigned int i;
    for (i = 0; i < total(editor); ++i) editor->rows[i].kept = editor->rows[i].current;
    editor->has_kept = 1;
}

int FM_RecipeEditor_setKept(struct FM_RecipeEditor *editor, unsigned int index, unsigned int value)
{
    if (!editor->has_kept || index >= editor->count || value >= editor->rows[index].count) return 0;
    editor->rows[index].kept = (uint16_t)value;
    return 1;
}

int FM_RecipeEditor_show(struct FM_RecipeEditor *editor, int kept)
{
    unsigned int i;
    if (!editor->has_kept) return 0;
    for (i = 0; i < total(editor); ++i) {
        const struct FM_RecipeRow *row = &editor->rows[i];
        const unsigned int value = kept ? row->kept : row->current;
        if (editor->store.read(editor->store.context, row) != (int)value &&
            !editor->store.write(editor->store.context, row, value))
            return 0;
    }
    return 1;
}

int FM_RecipeEditor_settle(struct FM_RecipeEditor *editor)
{
    unsigned int i;
    int owed = 0;
    for (i = 0; i < total(editor); ++i)
        if (editor->rows[i].owed && !ask(editor, &editor->rows[i], editor->rows[i].wanted)) owed = 1;
    return owed;
}

void FM_RecipeEditor_accept(struct FM_RecipeEditor *editor)
{
    editor->store.close(editor->store.context, 1);
}

int FM_RecipeEditor_cancel(struct FM_RecipeEditor *editor)
{
    editor->store.close(editor->store.context, 0);
    return FM_RecipeEditor_settle(editor);
}

/* "+2", "0", "-3". */
static void signed_number(int number, char *out, unsigned int size)
{
    char digits[8];
    unsigned int n = (unsigned int)(number < 0 ? -number : number), length = 0, i = 0;
    do digits[length++] = (char)('0' + n % 10); while ((n /= 10) && length < sizeof digits);
    if (size < length + 2) { if (size) out[0] = 0; return; }
    if (number) out[i++] = number < 0 ? '-' : '+';
    while (length) out[i++] = digits[--length];
    out[i] = 0;
}

int FM_RecipeEditor_choice(const struct FM_RecipeEditor *editor, unsigned int index,
                           unsigned int value, char *name, unsigned int size,
                           struct FM_Icon *artwork)
{
    const struct FM_RecipeRow *row;
    *artwork = (struct FM_Icon){0};
    if (size) name[0] = 0;
    if (index >= editor->count || value >= editor->rows[index].count) return 0;
    row = &editor->rows[index];
    if (row->source == FM_RecipeRow_ACTION) {
        struct FM_ActionOption option;
        if (!FM_RecipeEditor_option(row, value, &option)) return 0;
        host_text(editor, &option.caption, name, size);
        if (row->kind == FM_RecipeRow_SCALE) {
            int number;
            if (editor->host && editor->host->whole_step &&
                editor->host->whole_step(row->action, row->count, action_index(row, value), &number))
                signed_number(number, name, size);
            else if (size) (void)step_number(name, &number);
        } else {
            *artwork = option.artwork;
        }
    } else {
        const struct FM_CustomValue *carried = custom_value(row);
        if (custom_choices(row)) {
            struct FM_ActionOption option;
            if (!FM_RecipeEditor_option(row, value, &option)) return 0;
            host_text(editor, &option.caption, name, size);
        } else if (carried && carried->texts) {
            copy_text(name, carried->texts[value], size);
        } else {
            signed_number((int)value + row->minimum, name, size);
        }
    }
    return 1;
}

int FM_RecipeEditor_text(const struct FM_RecipeEditor *editor, unsigned int index,
                         struct FM_RecipeRowText *out)
{
    struct FM_Icon artwork;
    struct FM_MenuNode node;
    memset(out, 0, sizeof *out);
    if (index >= editor->count) return 0;
    const struct FM_RecipeRow *row = &editor->rows[index];
    if (row->menu_node != FM_MENU_NONE && FM_Menu_getNode(row->menu_node, &node) == FM_Result_DONE)
        host_text(editor, &node.label, out->name, sizeof out->name);
    if (!FM_RecipeEditor_choice(editor, index, row->current, out->value, sizeof out->value,
                                &artwork)) return 0;
    if (row->source == FM_RecipeRow_ACTION && row->kind != FM_RecipeRow_SCALE) {
        struct FM_ActionOption option;
        if (FM_RecipeEditor_option(row, row->current, &option) && option.description.utf8)
            copy_text(out->note, option.description.utf8, sizeof out->note);
    }
    return 1;
}

int FM_RecipeEditor_shift(const struct FM_RecipeEditor *editor, int *red, int *blue)
{
    if (editor->shift_of < 0) return 0;
    *red = (int)editor->rows[editor->count].current - (int)editor->rows[editor->count].zero;
    *blue = (int)editor->rows[editor->count + 1u].current -
        (int)editor->rows[editor->count + 1u].zero;
    return 1;
}

int FM_RecipeEditor_setShift(struct FM_RecipeEditor *editor, int red, int blue)
{
    const int values[2] = {red, blue};
    int done = 1;
    unsigned int i;
    if (editor->shift_of < 0) return 0;
    for (i = 0; i < 2; ++i) {
        struct FM_RecipeRow *row = &editor->rows[editor->count + i];
        const int position = values[i] + (int)row->zero;
        if (position < 0 || position >= row->count) continue;
        /* A place still owed to the camera is not where the row stays. */
        if (position == row->current && !row->owed) continue;
        row->wanted = (uint16_t)position;
        if (!ask(editor, row, (unsigned int)position)) done = 0;
    }
    return done;
}

int FM_RecipeEditor_stepShift(struct FM_RecipeEditor *editor, int red, int blue)
{
    int values[2] = {red, blue};
    unsigned int i;
    if (editor->shift_of < 0) return 0;
    for (i = 0; i < 2; ++i) {
        const struct FM_RecipeRow *row = &editor->rows[editor->count + i];
        values[i] += (int)(row->owed ? row->wanted : row->current) - (int)row->zero;
    }
    return FM_RecipeEditor_setShift(editor, values[0], values[1]);
}
