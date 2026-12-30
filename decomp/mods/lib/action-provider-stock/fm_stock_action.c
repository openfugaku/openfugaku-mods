/* The camera's own settings and commands as actions; see fm_stock_action.h. */
#include "fm_stock_action.h"
#include "fm_menu_events.h"
#include "fm_stock_menu_native.h"
#include "fujimod_actions.h"
#include "x70_bitmaps.h"
#include "fm_stock_resources.h"
#include "fm_action_declare.h"
#include "fm_stock_action_resources.h"
#include "x70_menu.h"
#include "x70_menu_rows.h"
#include "x70_mod_settings.h"
#include "x70_resources.h"
#include "x70_settings.h"
#include "../resources/qfn-stock/stock_actions.h"
#include <string.h>

extern int ui_setting_availability(unsigned int setting, unsigned int key);

#define STOCK_KEY_BACK 9u /* stock's raw BACK key */

/* Where a row's options and apply come from. */
enum source {
    SOURCE_NONE,
    SOURCE_TABLE,    /* a stock setting, listing the options of the row's own table */
    SOURCE_PAGE,     /* one option of the setting the row's page holds */
    SOURCE_ACTION,   /* the setting's action, as lib/menu/rows found it */
    SOURCE_ITEM,     /* a lib/menu declaration's own choices */
    SOURCE_CHECKBOX, /* a lib/menu declaration's checkbox */
    SOURCE_COMMAND,  /* a lib/menu declaration's activate */
    SOURCE_NATIVE,  /* a camera command with its own controller */
    SOURCE_CONTROL,  /* a stock control with its own option presentation */
};

struct stock_action {
    struct x70_menu_row row;
    struct qfn_stock_action setting;      /* TABLE, PAGE: the setting's value semantics */
    const struct x70_menu_node *options;  /* TABLE, PAGE: the table that lists the options */
    enum FM_SettingId setting_id;
    enum source source;
    const struct FM_StockActionNative *native;
};

static const struct FM_StockDisplay *display;

__attribute__((weak))
const struct FM_StockActionNative *Focalized_rawMenuAction(const struct x70_menu_row *row)
{
    (void)row;
    return 0;
}

__attribute__((weak))
bool FM_StockAction_usesRowOptions(const struct x70_menu_row *row)
{
    (void)row;
    return false;
}

__attribute__((weak))
void FM_StockAction_applied(const struct x70_menu_row *row, unsigned int setting,
                            unsigned int key)
{
    (void)row;
    (void)setting;
    (void)key;
}

__attribute__((weak))
enum FM_SettingId FM_StockAction_setting(const struct x70_menu_row *row)
{
    (void)row;
    return FM_Setting_None;
}

__attribute__((weak))
int FM_StockAction_count(const struct x70_menu_row *row, enum FM_SettingId id)
{
    (void)row;
    (void)id;
    return 0;
}

__attribute__((weak))
bool FM_StockAction_option(const struct x70_menu_row *row, enum FM_SettingId id, int index,
    struct FM_ActionOption *out)
{
    (void)row;
    (void)id;
    (void)index;
    (void)out;
    return false;
}

__attribute__((weak))
uint32_t FM_StockAction_current(const struct x70_menu_row *row, enum FM_SettingId id)
{
    (void)row;
    (void)id;
    return FM_ACTION_NONE;
}

__attribute__((weak))
bool FM_StockAction_change(const struct x70_menu_row *row, enum FM_SettingId id, uint32_t key, bool commit)
{
    (void)row;
    (void)id;
    (void)commit;
    return key == FM_ACTION_NONE;
}

__attribute__((weak))
bool FM_StockAction_busy(const struct x70_menu_row *row, enum FM_SettingId id)
{
    (void)row;
    (void)id;
    return false;
}

__attribute__((weak))
int FM_StockAction_selectPageOption(const struct x70_menu_row *row)
{
    (void)row;
    return 0;
}

void FM_StockMenu_opened(const struct x70_menu_row *row)
{
    if (FM_StockAction_selectPageOption(row)) FM_MenuChanged_emit();
}

__attribute__((weak))
int FM_StockAction_commitsPageSetting(const struct x70_menu_row *row)
{
    (void)row;
    return 0;
}

__attribute__((weak))
unsigned int FM_StockAction_qChoiceArtwork(unsigned int setting, unsigned int key)
{
    (void)setting;
    (void)key;
    return 0;
}

void FM_StockAction_setDisplay(const struct FM_StockDisplay *registered)
{
    display = registered;
}

static int FM_StockAction_hasTable(const struct x70_menu_node *node)
{
    return node && node->children_18 && node->records_1c;
}

/* The setting of `node`, reading `node`'s own option table. */
static void FM_StockAction_tableSetting(struct stock_action *action, const struct x70_menu_node *node,
                         const struct fujimod_action *choice)
{
    if (choice && choice->ops == &qfn_stock_action_ops) {
        action->setting = *(const struct qfn_stock_action *)choice;
        /* Keep specialized readers such as ISO. The generic Q/Fn provider
         * can use different keys from this row (combined PIXEL vs L/M/S). */
        if (action->setting.current == qfn_stock_current)
            action->setting.current = qfn_stock_menu_current;
    } else {
        action->setting = (struct qfn_stock_action){
            .setting = x70_menu_node_setting(node), .current = qfn_stock_menu_current};
    }
    action->setting.count = 0;
    action->setting.popup_children = node->children_18;
    action->setting.popup_records = node->records_1c;
    action->options = node;
}

/* A stock setting whose options are its row's own table, as stock's popup
 * lists them. */
static int FM_StockAction_listsOwnTable(const struct stock_action *action)
{
    const struct x70_menu_row *row = &action->row;
    const struct qfn_stock_action *setting = (const struct qfn_stock_action *)row->choice;
    return FM_StockAction_hasTable(row->child) && row->choice && row->choice->ops == &qfn_stock_action_ops &&
        x70_menu_node_setting(row->child) == setting->setting &&
        ((setting->popup_children && setting->popup_records) ||
         FM_StockAction_usesRowOptions(row));
}

static int FM_StockAction_resolve(FM_ActionId id, struct stock_action *out)
{
    const struct x70_menu_node *parent;
    struct x70_menu_row *row = &out->row;
    unsigned int raw;
    memset(out, 0, sizeof *out);
    if (!FM_StockMenu_nativeRow(id, &parent, &raw) ||
        x70_menu_node_raw_row(parent, raw, row) <= 0) return 0;
    out->setting_id = FM_StockAction_setting(row);
    out->native = Focalized_rawMenuAction(row);
    if (out->native && out->native->command) {
        out->source = SOURCE_NATIVE;
    } else if (out->native && FM_StockAction_hasTable(row->child)) {
        FM_StockAction_tableSetting(out, row->child, 0);
        out->source = SOURCE_TABLE;
    } else if (out->setting_id == FM_Setting_FnAssignment || out->setting_id == FM_Setting_LcdBrightness ||
        out->setting_id == FM_Setting_LcdColor || out->setting_id == FM_Setting_EvfBrightness) {
        out->source = SOURCE_CONTROL;
    } else if (row->flags & X70_MENU_ROW_CHECKBOX) {
        out->source = row->item && row->item->activate ? SOURCE_CHECKBOX : SOURCE_NONE;
    } else if (row->kind == X70_MENU_ROW_CHOICE) {
        if (FM_StockAction_listsOwnTable(out)) {
            FM_StockAction_tableSetting(out, row->child, row->choice);
            out->source = SOURCE_TABLE;
        } else if (row->choice) {
            out->source = SOURCE_ACTION;
        } else if ((row->flags & X70_MENU_ROW_ITEM_CHOICES) && row->item) {
            out->source = SOURCE_ITEM;
        }
    } else if (row->kind == X70_MENU_ROW_COMMAND) {
        out->source = row->item ? SOURCE_COMMAND : SOURCE_NONE;
    } else if (row->kind == X70_MENU_ROW_NATIVE) {
        if (FM_StockAction_commitsPageSetting(row) && FM_StockAction_hasTable(row->parent)) {
            FM_StockAction_tableSetting(out, row->parent, 0);
            out->source = SOURCE_PAGE;
        }
    }
    return out->source != SOURCE_NONE;
}

/* Stock disables the row, or another setting holds its setting (face
 * detection holds PHOTOMETRY). */
static int FM_StockAction_disabled(const struct x70_menu_row *row)
{
    return row->status >= 2 || (row->flags & X70_MENU_ROW_HELD);
}

static bool FM_StockAction_choiceAllowed(const struct stock_action *action, uint32_t key)
{
    if (action->source == SOURCE_ACTION)
        return action_allowed(action->row.choice, key) != 0;
    return action->source != SOURCE_TABLE ||
        (x70_menu_node_option_shown(action->options, key) >= 0 &&
         ui_setting_availability(action->setting.setting, key) < 2);
}

static void FM_StockAction_copyText(struct FM_Text *out, const char *text)
{
    unsigned int length = 0;
    out->utf8[0] = 0;
    if (!text) return;
    while (text[length] && length + 1 < sizeof out->utf8) ++length;
    if (text[length])
        while (length && ((unsigned char)text[length] & 0xc0u) == 0x80u) --length;
    memcpy(out->utf8, text, length);
    out->utf8[length] = 0;
}

/* The first code point of UTF-8 `text`, or 0. */
static unsigned int FM_StockAction_firstCode(const char *text)
{
    const unsigned char *s = (const unsigned char *)text;
    if (!s || !s[0]) return 0;
    if (s[0] < 0x80u) return s[0];
    if ((s[0] & 0xe0u) == 0xc0u && s[1]) return (s[0] & 0x1fu) << 6 | (s[1] & 0x3fu);
    if ((s[0] & 0xf0u) == 0xe0u && s[1] && s[2])
        return (s[0] & 0x0fu) << 12 | (s[1] & 0x3fu) << 6 | (s[2] & 0x3fu);
    return 0;
}

/* Stock text encodes ASCII as private glyphs 0xe100 + byte; those are
 * characters, not icons. */
static int FM_StockAction_textIcon(unsigned int code)
{
    return code >= 0xe000u && code <= 0xf8ffu && (code < 0xe100u || code > 0xe1ffu);
}

static const char *FM_StockAction_stockText(unsigned int resource)
{
    static char text[385];
    unsigned int bytes = 0;
    if (FM_StockResources_text(resource, text, sizeof text, &bytes) != 1) return "";
    return text;
}

const char *FM_StockAction_stockCaption(unsigned int resource, int omit_icon)
{
    const char *text;
    if (x70_text_id(resource)) return x70_resource_caption(resource, omit_icon);
    text = FM_StockAction_stockText(resource);
    if (omit_icon) {
        unsigned int code = FM_StockAction_firstCode(text);
        if (FM_StockAction_textIcon(code)) return text + (code <= 0xffffu ? 3 : 4);
    }
    return text;
}

unsigned int FM_StockAction_stockArtwork(unsigned int resource)
{
    unsigned int code;
    if (!resource) return 0;
    if (FM_StockAction_textIcon(resource)) return resource;
    if ((resource & 0xffff0000u) == 0xff000000u) return resource;
    /* A mod's own artwork in a stock record: an added choice's Q value. */
    if (x70_bitmap_resource(resource)) return resource;
    code = FM_StockAction_firstCode(FM_StockAction_stockCaption(resource, 0));
    return FM_StockAction_textIcon(code) ? code : 0;
}

/* Run a declaration's activation and pass on what it asks of whatever
 * covers stock's display. Returns 0 when it asks for the row's own page
 * (X70_MENU_ACTIVATION_OPEN) and did nothing else. */
static int FM_StockAction_activate(const struct x70_menu_item *item)
{
    unsigned int handed = 0;
    switch (x70_menu_activate(item, &handed)) {
    case X70_MENU_ACTIVATION_OPEN:
        return 0;
    case X70_MENU_ACTIVATION_CLOSE:
        if (display && display->menuClosed) display->menuClosed();
        break;
    case X70_MENU_ACTIVATION_KEY:
        if (display && display->key) display->key(handed);
        break;
    default:
        break;
    }
    return 1;
}

static void FM_StockAction_setArtwork(struct FM_Icon *out, unsigned int artwork)
{
    out->kind = artwork ? FM_IconKind_ARTWORK : FM_IconKind_NONE;
    out->value = artwork;
}

/* What a declared choice draws beside its name: the choice's bitmap, else
 * the artwork of the caption resource it names (lib/resources' resolution:
 * a bound bitmap, the resource's icon, or the glyph its text begins with).
 * MENU STYLE names theme swatches; FILM ICONS names its sample bitmaps. */
static unsigned int FM_StockAction_declaredChoiceArtwork(const struct x70_menu_item *item,
                                                         unsigned int key)
{
    struct x70_text_view view;
    const struct x70_text_resource *text;
    const struct x70_bitmap_text_icon *binding;
    unsigned int artwork = x70_menu_choice_bitmap(item, key), icon;
    if (artwork) return artwork;
    artwork = x70_menu_choice_resource(item, key);
    if (!artwork) return 0;
    if (x70_bitmap_resource(artwork)) return artwork;
    text = x70_text_view(artwork, &view);
    if (!text) return FM_StockAction_stockArtwork(artwork);
    binding = x70_bitmap_text_icon(artwork);
    icon = binding ? binding->bitmap_id : text->icon;
    if (icon && icon != artwork)
        return x70_bitmap_resource(icon) ? icon : FM_StockAction_stockArtwork(icon);
    return FM_StockAction_stockArtwork(artwork);
}

/* What a stock choice draws beside its name: its popup record's own
 * artwork, else what the mod that added the choice declares, else the Q
 * menu's tile artwork for the same setting and value.
 * The Q record is the one Q's own renderer draws (q_menu_x70_110.c). */
static unsigned int FM_StockAction_choiceArtwork(unsigned int setting, unsigned int key,
                                                 unsigned int artwork)
{
    if (!artwork && setting) artwork = x70_stock_choice_artwork(setting, key);
    if (!artwork && setting)
        artwork = FM_StockAction_stockArtwork(FM_StockAction_qChoiceArtwork(setting, key));
    return artwork;
}

/* A choice's artwork, at the height its mod draws its own pictures. */
static void FM_StockAction_setChoiceArtwork(struct FM_ActionOption *out, unsigned int setting,
                                            unsigned int key, unsigned int artwork)
{
    FM_StockAction_setArtwork(&out->artwork, artwork);
    if (setting && x70_bitmap_resource(artwork))
        out->artwork_height = (unsigned char)x70_stock_choice_artwork_height(setting, key);
}

/* The key the setting holds, when the table lists it. */
static uint32_t FM_StockAction_tableCurrent(const struct stock_action *action)
{
    unsigned int key;
    if (!action->setting.current) return FM_ACTION_NONE;
    key = action->setting.current(&action->setting);
    return x70_menu_node_option_shown(action->options, key) >= 0 ? key : FM_ACTION_NONE;
}

static int FM_StockAction_itemAllowed(const struct x70_menu_item *item, unsigned int key)
{
    return key < x70_menu_item_choice_count(item) &&
        (!item->dynamic_choices || !item->dynamic_choices->allowed ||
         item->dynamic_choices->allowed(item, key));
}

static enum FM_Result FM_StockAction_get(void *self, FM_ActionId id, struct FM_Action *out)
{
    struct stock_action action;
    const struct x70_menu_row *row = &action.row;
    (void)self;
    if (!out || !FM_StockAction_resolve(id, &action)) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    out->kind = FM_ActionKind_CHOICE;
    out->enabled = !FM_StockAction_disabled(row);
    if (row->flags & X70_MENU_ROW_HELD)
        FM_StockAction_setArtwork(&out->reason_icon,
                   x70_setting_constraint_reason((unsigned int)row->parent->id_8, row->key));
    out->current = FM_ACTION_NONE;
    out->label.resource = row->label_text ? 0 : row->label;
    /* The action's name is stock's text without the row's icon glyph. */
    FM_StockAction_copyText(&out->label, row->label_text ? row->label_text :
                            FM_StockAction_stockCaption(row->label, 1));
    /* A declaration may explain its choices. */
    if (row->item) out->description.utf8 = row->item->choice_description;
    switch (action.source) {
    case SOURCE_TABLE:
        out->count = (int)x70_menu_node_option_count(action.options);
        out->current = FM_StockAction_tableCurrent(&action);
        break;
    case SOURCE_ACTION:
        out->count = (int)action_count(row->choice);
        out->current = action_current(row->choice);
        break;
    case SOURCE_ITEM:
        out->count = (int)x70_menu_item_choice_count(row->item);
        out->current = x70_menu_item_choice_current(row->item);
        break;
    case SOURCE_CHECKBOX:
        out->kind = FM_ActionKind_TOGGLE;
        out->count = 2;
        out->current = (row->flags & X70_MENU_ROW_CHECKED) != 0;
        break;
    case SOURCE_CONTROL:
        out->kind = action.setting_id == FM_Setting_FnAssignment ? FM_ActionKind_CHOICE : FM_ActionKind_RANGE;
        out->count = FM_StockAction_count(row, action.setting_id);
        out->current = FM_StockAction_current(row, action.setting_id);
        break;
    default:
        out->kind = FM_ActionKind_COMMAND;
        break;
    }
    if (action.setting_id != FM_Setting_None)
        out->busy = FM_StockAction_busy(row, action.setting_id);
    return FM_Result_DONE;
}

static bool FM_StockAction_isEnabled(void *self, FM_ActionId id)
{
    struct stock_action action;
    (void)self;
    return FM_StockAction_resolve(id, &action) && !FM_StockAction_disabled(&action.row);
}

/* A declaration's description of one of its choices: the choice at place
 * `key` when the action lists the declaration's own choices, and otherwise
 * the choice whose value is `key`. Null when it has none. */
static const char *FM_StockAction_choiceDescription(const struct x70_menu_item *item,
                                                    int by_place, unsigned int key)
{
    const struct x70_setting_choice *choice;
    unsigned int place = 0;
    for (choice = item ? item->choices : 0; choice && choice->name; ++choice, ++place)
        if (by_place ? place == key : (unsigned int)choice->value == key)
            return choice->description;
    return 0;
}

static enum FM_Result FM_StockAction_getOption(void *self, FM_ActionId id, int index, struct FM_ActionOption *out)
{
    struct stock_action action;
    const struct x70_menu_row *row = &action.row;
    unsigned int key, artwork;
    (void)self;
    if (!out || index < 0 || !FM_StockAction_resolve(id, &action)) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    switch (action.source) {
    case SOURCE_TABLE:
        key = x70_menu_node_option_key(action.options, (unsigned int)index);
        if (key == ACTION_VALUE_NONE) return FM_Result_REJECTED;
        out->opens = FM_StockMenu_optionPage(action.options, key);
        out->allowed = ui_setting_availability(x70_menu_node_setting(action.options), key) < 2;
        artwork = FM_StockAction_choiceArtwork(x70_menu_node_setting(action.options), key,
                                               x70_menu_node_option_artwork(action.options, key));
        x70_menu_node_option_caption(action.options, key, artwork != 0, out->caption.utf8,
                                     sizeof out->caption.utf8);
        /* Stock draws some tables' options itself (MIC LEVEL ADJUSTMENT's
         * level meters): their records name neither text nor artwork, and
         * the setting's own action names them. */
        if (!out->caption.utf8[0] && !artwork && row->choice)
            action_caption(row->choice, key, out->caption.utf8, sizeof out->caption.utf8);
        FM_StockAction_setChoiceArtwork(out, x70_menu_node_setting(action.options), key, artwork);
        break;
    case SOURCE_ACTION:
        key = action_key(row->choice, (unsigned int)index);
        if (key == ACTION_VALUE_NONE) return FM_Result_REJECTED;
        out->allowed = action_allowed(row->choice, key) != 0;
        action_caption(row->choice, key, out->caption.utf8, sizeof out->caption.utf8);
        FM_StockAction_setChoiceArtwork(out, row->setting, key,
            FM_StockAction_choiceArtwork(row->setting, key, action_artwork(row->choice, key)));
        break;
    case SOURCE_ITEM:
        key = (unsigned int)index;
        if (key >= x70_menu_item_choice_count(row->item)) return FM_Result_REJECTED;
        out->allowed = FM_StockAction_itemAllowed(row->item, key) != 0;
        FM_StockAction_copyText(&out->caption, x70_menu_item_choice_label(row->item, key));
        /* The choice's own artwork, as stock's popup draws it beside the
         * name: its caption resource carries that icon (a bitmap sample for
         * FILM ICONS, a theme swatch for MENU STYLE). */
        artwork = FM_StockAction_declaredChoiceArtwork(row->item, key);
        if (!row->item->dynamic_choices && row->item->choices)
            artwork = FM_StockAction_choiceArtwork(row->setting,
                (unsigned int)row->item->choices[key].value, artwork);
        FM_StockAction_setArtwork(&out->artwork, artwork);
        break;
    case SOURCE_CHECKBOX:
        if (index > 1) return FM_Result_REJECTED;
        key = (unsigned int)index;
        out->allowed = true;
        FM_StockAction_copyText(&out->caption, index ? "ON" : "OFF");
        break;
    case SOURCE_CONTROL:
        return FM_StockAction_option(row, action.setting_id, index, out) ?
            FM_Result_DONE : FM_Result_REJECTED;
    default:
        return FM_Result_REJECTED;
    }
    out->key = key;
    out->description.utf8 = FM_StockAction_choiceDescription(row->item,
        action.source == SOURCE_ITEM, key);
    if (!out->description.utf8 && (action.source == SOURCE_TABLE || action.source == SOURCE_ACTION)) {
        unsigned int setting = action.source == SOURCE_TABLE ? action.setting.setting : row->setting;
        out->description.utf8 = x70_resources_option_description(setting, key);
    }
    return FM_Result_DONE;
}

/* Commit a lib/menu declaration's own choice. */
static void FM_StockAction_commitItem(const struct x70_menu_item *item, unsigned int key)
{
    if (item->dynamic_choices) {
        if (item->dynamic_choices->apply) item->dynamic_choices->apply(item, key);
    } else if (item->value && item->choices) {
        *(volatile int *)item->value = item->choices[key].value;
        if (item->changed) item->changed(item->choices[key].value);
        if (item->file) FM_NativeSettingsRequestSave(item->file, 0);
    }
}

static enum FM_Result FM_StockAction_apply(void *self, FM_ActionId id, uint32_t key)
{
    struct stock_action action;
    const struct x70_menu_row *row = &action.row;
    (void)self;
    if (!FM_StockAction_resolve(id, &action) || FM_StockAction_disabled(row)) return FM_Result_REJECTED;
    /* A command takes no option. */
    if ((action.source == SOURCE_PAGE || action.source == SOURCE_COMMAND || action.source == SOURCE_NATIVE) &&
        key != FM_ACTION_NONE) return FM_Result_REJECTED;
    switch (action.source) {
    case SOURCE_TABLE:
        if (!FM_StockAction_choiceAllowed(&action, key))
            return FM_Result_REJECTED;
        if (action.native) {
            if (action.native->apply(row, key) != FM_Result_DONE)
                return FM_Result_REJECTED;
        } else if (action.setting_id == FM_Setting_None) {
            (void)FM_StockAction_selectPageOption(row);
            qfn_stock_menu_apply(&action.setting, key);
        } else if (!FM_StockAction_change(row, action.setting_id, key, true))
            return FM_Result_REJECTED;
        break;
    case SOURCE_PAGE:
        key = row->key;
        qfn_stock_menu_apply(&action.setting, key);
        break;
    case SOURCE_ACTION:
        if (action.setting_id == FM_Setting_None) {
            if (!action_apply(row->choice, key)) return FM_Result_REJECTED;
        } else if (!FM_StockAction_choiceAllowed(&action, key) ||
                   !FM_StockAction_change(row, action.setting_id, key, true)) {
            return FM_Result_REJECTED;
        }
        break;
    case SOURCE_ITEM:
        if (!FM_StockAction_itemAllowed(row->item, key)) return FM_Result_REJECTED;
        FM_StockAction_commitItem(row->item, key);
        break;
    case SOURCE_CHECKBOX:
        if (key > 1u) return FM_Result_REJECTED;
        if (key == ((row->flags & X70_MENU_ROW_CHECKED) ? 1u : 0u)) break;
        if (!FM_StockAction_activate(row->item)) {
            /* The box did not change: its activation asks for the page the
             * row opens (a list whose rows are a check box for some entries
             * and a page for others). */
            if ((row->flags & X70_MENU_ROW_DECLARED_PAGE) && display && display->open)
                display->open(FM_StockMenu_rowId(row->parent, row->raw));
            return FM_Result_REJECTED;
        }
        break;
    case SOURCE_NATIVE:
        if (action.native->apply(row, key) != FM_Result_DONE)
            return FM_Result_REJECTED;
        break;
    case SOURCE_COMMAND:
        (void)FM_StockAction_activate(row->item);
        break;
    case SOURCE_CONTROL:
        if (!FM_StockAction_change(row, action.setting_id, key, true))
            return FM_Result_REJECTED;
        break;
    default:
        return FM_Result_REJECTED;
    }
    FM_StockAction_applied(row, action.options ? action.setting.setting : row->setting, key);
    FM_MenuChanged_emit();
    /* Stock leaves the page once one of its setting's options is chosen
     * (MF ASSIST: STANDARD). */
    if (action.source == SOURCE_PAGE && display && display->key) display->key(STOCK_KEY_BACK);
    return FM_Result_DONE;
}

/* Stock's menu commits a choice when it is chosen and has no preview of
 * one, except where the body previews a row itself. Ending a preview is
 * always accepted. */
static enum FM_Result FM_StockAction_preview(void *self, FM_ActionId id, uint32_t key)
{
    struct stock_action action;
    (void)self;
    if (FM_StockAction_resolve(id, &action) && action.setting_id != FM_Setting_None &&
        action.setting_id != FM_Setting_FnAssignment) {
        if (key != FM_ACTION_NONE && (FM_StockAction_disabled(&action.row) ||
            !FM_StockAction_choiceAllowed(&action, key)))
            return FM_Result_REJECTED;
        return FM_StockAction_change(&action.row, action.setting_id, key, false)
            ? FM_Result_DONE : FM_Result_REJECTED;
    }
    return key == FM_ACTION_NONE ? FM_Result_DONE : FM_Result_REJECTED;
}

static const struct FM_ActionProvider provider = {
    FM_StockAction_get, FM_StockAction_getOption, FM_StockAction_preview, FM_StockAction_apply, 0,
    .isEnabled = FM_StockAction_isEnabled,
};

void FM_StockAction_boot(void)
{
    (void)FM_Action_registerProvider(&provider, FM_ID_ANCHOR_FIRST, FM_ID_STOCK_MENU_LAST);
}

/* Translated mod text follows the camera's own UI language: the stock
 * language setting, or 0 (English) where stock-resources does not know it. */
unsigned int FM_Text_language(void)
{
    return FM_StockResources_language();
}
