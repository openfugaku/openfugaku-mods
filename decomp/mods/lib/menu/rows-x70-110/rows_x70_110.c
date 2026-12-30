/* X70 1.10 stock menu tables read as rows: availability, row kinds, label
 * and value columns, option captions and the SET-UP, shooting and playback
 * tab rails. */
#if defined(__GNUC__) && !defined(__clang__) && defined(__OPTIMIZE__)
#pragma GCC optimize ("Os")
#endif

#include "api.h"
#include "shooting_heading.h"
#include "x70_stock_captions.h"
#include "x70_menu.h"
#include <stdint.h>
#include "x70_action_resources.h"
#include "x70_resources.h"
#include "fujimod_actions.h"
#include "../rows/rows_body.h"
#include "../../resources/qfn-stock/stock_actions.h"
#include "ui/core/ui_core_state_views.h"
#include "ui/menus/overlay_menu_ui_state.h"
#include "ui/menus/parameters.h"
#include "ui/menus/descriptor_style_views.h"
#include "ui/menus/selection_renderer_views.h"
#include "ui/menus/selection_tree_draw.h"
#include "ui/menus/selection_value_draw.h"
#include "ui/core/ui_menu_tree_accessors.h"
#include <string.h>

#define TABLE_LIMIT 1000u
#define SETUP_EVENT 0x49
#define SHOOTING_EVENT 1
#define PLAYBACK_EVENT 0x37
#define SCREEN_SETUP_EVENT 0x58
#define PC_SAVE_MANUAL_EVENT 0x5e
#define PC_SAVE_MANUAL_SETTING 0xbe
#define SETUP_TITLE 0x115u
#define SETUP_TITLE_VECTOR (0xff000000u | 0x2d6u) /* stock GVFF 0x2d6 */
#define SHOOTING_TITLE 0x122u
#define PLAYBACK_TITLE 0x149u
#define PLAYBACK_TAB_COUNT 6u
#define SETUP_TAB_COUNT 8u
#define SECONDARY_TAB_COUNT 3u
#define PLAYBACK_BADGE 0x156647ffu
#define DISPLAY_ITEMS_SETTING 0x236 /* DISP. CUSTOM SETTING: independent ON/OFF rows */
#define SCENE_POSITION_SETTING 0x166
#define CHECKBOX_ON X70_MENU_BITMAP(0x3c5)
#define CHECKBOX_OFF X70_MENU_BITMAP(0x665)

extern struct x70_menu_node ui_setup_menu_node, ui_shooting_menu_node;
int overlay_choice_setting_available(unsigned int event, unsigned int setting);
extern const struct fujimod_action *x70_qfn_action_for_setting(unsigned int)
    __attribute__((weak));

/* PLAYBACK MENU's root, PLAYMENU (stock 0x00a7c2c8). */
#define PLAYBACK_ROOT ((const struct x70_menu_node *)menu_tree_roots[PLAYBACK_EVENT])

static int table_end(const struct x70_menu_node *node, unsigned int raw)
{
    return node->children_18[raw].key == (int)X70_MENU_CHILD_END_KEY &&
        !node->children_18[raw].node;
}

/* Both arrays address words: a node whose table was never written is not
 * a table. */
static int table_readable(const struct x70_menu_node *node)
{
    return node && node->children_18 && node->records_1c &&
        !((uintptr_t)node->children_18 & 3u) && !((uintptr_t)node->records_1c & 3u);
}

/* Stock keeps the source display mode while SET-UP owns its menu controller
 * (accessor 0x00f5ac2c); modes 4 and 6 are playback. */
static int playback_context(void)
{
    struct big_state *state = READ(g_00c61390);
    int mode = state ? READ(state->value_ce08) : 0;
    return mode == 4 || mode == 6;
}

/* While stock's menu cursor shows `parent`, its status column is what stock
 * draws (including mod rows); otherwise availability is asked per row. */
int x70_menu_rows_body_status(const struct x70_menu_node *parent, unsigned int raw,
                              const struct x70_menu_item *item)
{
    if (READ(menu_cursor.active_1368) && READ(menu_cursor.node_0) == parent)
        return READ(menu_cursor.status_20[raw]);
    /* Off stock's cursor (a presented page), a declaration's own state. */
    if (item) return item->heading || (item->disabled && item->disabled(item)) ? 2 : 0;
    return ui_setting_availability(parent->id_8, (unsigned int)parent->children_18[raw].key);
}

unsigned int x70_menu_rows_body_epoch(const struct x70_menu_node *node)
{
    return READ(menu_cursor.active_1368) && READ(menu_cursor.node_0) == node ? 1u : 0u;
}

static int checkbox(const struct x70_menu_item *item)
{
    unsigned int artwork = item ? x70_menu_item_bitmap(item) : 0;
    return artwork == CHECKBOX_ON ? 1 : artwork == CHECKBOX_OFF ? 0 : -1;
}

static int checklist_page(const struct x70_menu_node *node,
                          const struct x70_menu_item *item)
{
    unsigned int raw;
    if (!item || !item->page || !node || !node->children_18) return 0;
    for (raw = 0; raw < TABLE_LIMIT && !table_end(node, raw); ++raw)
        if (checkbox(x70_menu_row_item(node, raw)) >= 0) return 1;
    return 0;
}

/* These leaf tables start native operations. */
static unsigned char operation_list_kind(const struct x70_menu_node *node)
{
    if (!node) return 0;
    if (node->index_0 == PC_SAVE_MANUAL_EVENT && node->id_8 == PC_SAVE_MANUAL_SETTING)
        return X70_MENU_ROW_PAGE;
    if (node->index_0 != PLAYBACK_EVENT) return 0;
    switch (node->id_8) {
    case 0x334: case 0x342: case 0x338: case 0x306: case 0x336: return X70_MENU_ROW_ACTIONS;
    default: return 0;
    }
}

static int is_page(const struct x70_menu_node *child, const struct x70_menu_item *item,
                   const struct fujimod_action *choice)
{
    unsigned int raw, has_nodes = 0, has_options = 0;

    if (!table_readable(child)) return 0;
    if (item && (item->page || item->open_page)) return 1;
    if (child->value_4 != 0 && child->value_4 != 5) return 0;
    for (raw = 0; raw < TABLE_LIMIT; ++raw) {
        if (table_end(child, raw)) {
            /* A page contains child settings. Leaf-only type-5 tables are
             * numeric choices; mixed ISO tables keep their choice action.
             * A type-5 table of child settings alone is a stock field
             * editor (DATE/TIME, INTERVAL TIMER SHOOTING), never a list. */
            if (child->value_4 == 5 && !has_options) return 0;
            return has_nodes && (!choice || !has_options);
        }
        if (child->children_18[raw].node) has_nodes = 1;
        else has_options = 1;
    }
    return 0;
}

/* overlay_draw_selection_caption (0x01a0a688) draws these rows' values in
 * place of their record word 0: MF ASSIST's short option name (word 1), and
 * SCREEN SET-UP's LCD BRIGHTNESS and LCD COLOR steps. */
static int caption_row(const struct x70_menu_node *parent, const struct x70_menu_node *node)
{
    int event = parent->index_0;
    if (!node) return 0;
    if (event == 1 || event == 0x35 || event == 0x82) return node->id_8 == 0x218;
    return event == SCREEN_SETUP_EVENT && (node->id_8 == 0x35 || node->id_8 == 0x38);
}

/* Row kind and choice in stock's precedence: a page with its own handlers,
 * an action popup, a check box page, a declared page, the setting's own
 * table, then a declaration's command. */
static unsigned char row_kind(const struct x70_menu_row *row,
                              const struct fujimod_action **choice)
{
    const struct x70_menu_item *item = row->item;
    const struct x70_menu_node *child = row->child;
    const struct x70_menu_item *page = item && item->open_page ? item->open_page : item;
    const int presentable = x70_menu_page_presentable(item);
    const unsigned char operations = operation_list_kind(child);

    *choice = 0;
    /* A presenter hosts a page with its own input or event handlers too:
     * their dialogs and keyboard publish their state for it to draw. */
    if (presentable && page->page && (page->input || page->event)) return X70_MENU_ROW_PAGE;
    if (operations) return operations;
    *choice = row->setting ? qfn_stock_action_for_setting(row->setting) : 0;
    if (!*choice && row->setting >= X70_MOD_SETTING_FIRST && x70_qfn_action_for_setting)
        *choice = x70_qfn_action_for_setting(row->setting);
    if ((child && child->id_8 == DISPLAY_ITEMS_SETTING) || checklist_page(child, item))
        return X70_MENU_ROW_CHECKLIST;
    if (presentable || is_page(child, item, *choice)) return X70_MENU_ROW_PAGE;
    if (*choice || (item && row->setting >= X70_MOD_SETTING_FIRST &&
                    (item->dynamic_choices ? item->dynamic_choices->apply != 0 :
                     item->choices && item->value))) return X70_MENU_ROW_CHOICE;
    if (item && item->activate) return X70_MENU_ROW_COMMAND;
    /* A declaration without an action or a page (RECIPE's fields) shows its
     * value; a page that paints itself (.draw) is stock's to show. */
    return item && !page->page ? X70_MENU_ROW_VALUE : X70_MENU_ROW_NATIVE;
}

void x70_menu_rows_body_describe(struct x70_menu_row *row)
{
    const struct x70_menu_node *parent = row->parent, *child = row->child;
    const struct x70_menu_item *item = row->item;
    const struct x70_menu_record *record = &parent->records_1c[row->raw];
    int box = checkbox(item);

    row->setting = item ? x70_menu_item_setting(item) : 0;
    if (!row->setting && child) row->setting = (unsigned int)child->id_8;
    /* overlay_draw_selection_tree (0x019fd238) grays a row whose setting
     * overlay_choice_setting_available (0x01a085fc) reports held. */
    if (!item && child &&
        overlay_choice_setting_available((unsigned int)parent->index_0, (unsigned int)child->id_8))
        row->flags |= X70_MENU_ROW_HELD;
    row->kind = row_kind(row, &row->choice);
    if (row->kind == X70_MENU_ROW_ACTIONS) row->flags |= X70_MENU_ROW_OPENS_ACTIONS;
    if (operation_list_kind(parent)) {
        row->flags |= X70_MENU_ROW_IN_ACTIONS;
        /* ERASE's key 0 is its BACK row. */
        row->kind = parent->id_8 == 0x334 && row->key == 0 ?
            X70_MENU_ROW_BACK : X70_MENU_ROW_NATIVE;
    }
    /* X70 1.10 overlay_draw_selection_tree (0x019fd238) labels root rows
     * with record word 0 (0x019fd37c) and child rows with word 1
     * (0x019fd8a0); caption contents never select the record word. */
    row->label = (unsigned int)(parent != menu_tree_roots[parent->index_0] ?
                                record->word[1] : record->word[0]);
    if (parent->index_0 == SHOOTING_EVENT && child &&
        child->id_8 == SCENE_POSITION_SETTING && !overlay_mode_has_panel_header()) {
        row->label = FM_X70_shootingHeadingResource(ov48_ui.value->mode,
                                                      ov48_parameters.value->menu_variant);
        if (row->status == 2) row->kind = X70_MENU_ROW_HEADING;
    }
    if (!item && caption_row(parent, child)) row->flags |= X70_MENU_ROW_LIVE_CAPTION;
    if (box >= 0) row->flags |= X70_MENU_ROW_CHECKBOX | (box ? X70_MENU_ROW_CHECKED : 0u);
    /* A declared page is presented through its scope (x70_menu_page_present). */
    if (row->kind == X70_MENU_ROW_PAGE && x70_menu_page_presentable(item)) {
        row->flags |= X70_MENU_ROW_DECLARED_PAGE;
        row->node = x70_menu_item_node(item->open_page ? item->open_page : item);
    }
}

static unsigned int child_word(const struct x70_menu_node *node, unsigned int key,
                               unsigned int word)
{
    unsigned int raw;
    if (!table_readable(node)) return 0;
    for (raw = 0; raw < TABLE_LIMIT && !table_end(node, raw); ++raw)
        if ((unsigned int)node->children_18[raw].key == key)
            return (unsigned int)node->records_1c[raw].word[word];
    return 0;
}

static unsigned int caption_resource(const struct x70_menu_node *node)
{
    int step;
    if (node->id_8 == 0x218)
        return child_word(node, ui_setting_current_value(0x218), 1);
    step = ui_setting_get_current_profile_value_forward(node->id_8, 0);
    step = uicom_map_setting_code(node->id_8 == 0x35 ? 0x33 : 0x38, step, 1, 2);
    /* Steps 0..9 draw resources 0x32 down to 0x29; others 0x28. */
    return step >= 0 && step <= 9 ? 0x32u - (unsigned int)step : 0x28u;
}

/* overlay_draw_selection_caption (0x01a0a688): the value a tree row draws
 * in place of its record caption `recorded` (the current option's word 0)
 * for current value `key`, or 0 where stock draws no value. Its cases that
 * format text (focal lengths, color temperatures, names) draw the record
 * caption here. */
static unsigned int stock_caption(const struct x70_menu_row *row, unsigned int key,
                                  unsigned int recorded)
{
    const struct ov48_ui_values *ui = ov48_ui.value;
    const struct ov48u_caption_configuration *configuration = ov48u_caption_configuration;
    const unsigned int setting = (unsigned int)row->node->id_8;
    unsigned int mode;
    int format, speed;
    if (!ui || !row->parent) return recorded;
    mode = (unsigned int)ui->mode;
    switch (row->parent->index_0) {
    case 1:
    case 0x35:
    case 0x82:
        switch (setting) {
        case SCENE_POSITION_SETTING:
            return overlay_mode_has_panel_header() == 0 ? 0u : recorded;
        case 0x179: /* the interval timer's format */
            /* overlay_query_caption_format (0x00f5af88) calls this. */
            format = ui_get_record_capture_transition_policy();
            if (format == 5) return 0xff00061cu;
            if (format == 4) return 0xff000473u;
            if (format == 3) return 0xff000470u;
            if (format == 1) return 0xff000472u;
            return format == 2 ? 0xff000471u : recorded;
        case 0x280: /* face detection holds PHOTOMETRY */
            return configuration->enabled == 1 && ui->ui_disp_face_detect_mode == 1 ?
                0xff000420u : recorded;
        case 0x18b:
            return ui->ccd_raw == 1 ? 0x334u : recorded;
        case 0x1ca:
            if (ui->alternate_style == 0) return 0x45eu;
            return ui->alternate_style == 8 ? 0xde0u : recorded;
        case 0x1d9: /* ISO */
            if (uicom_iso_value_is_auto_variant((int)key)) return recorded;
            return key == 0 && mode - 1u < 0x20u && ((1u << (mode - 1u)) & 0x9ffffc91u) ?
                0x28bu : recorded;
        case 0x169:
            if (mode != 0x20u) return recorded;
            return (unsigned int)ui_menu_read_child_record_word(0x1a, 0x16a,
                uicom_map_setting_code(0x16a,
                    ui_setting_get_current_profile_value_forward(0x16a, 0), 1, 0), 0);
        case 0x2d0: /* a TTL flash on the hot shoe */
            return configuration->mode == 1 && ui->hot_shoe_flash_ttl == 1 ? 0x5d3u : recorded;
        case 0x14: /* DIGITAL TELE-CONV.: the focal length for the lens in use */
            /* A mod that stands for the setting writes its own caption where
             * stock's table holds the compact OFF text. */
            if (x70_text_id((x70_resource_id)recorded)) return recorded;
            if (ui->descriptor_variant != 1 && ui->descriptor_variant != 2) return 0xdd2u;
            if (ui->descriptor_group == 1) return ui->descriptor_variant == 1 ? 0xdceu : 0xdcfu;
            return ui->descriptor_variant == 1 ? 0xdd0u : 0xdd1u;
        case 0x4f: case 0x229: case 0x22a: case 0x22f: case DISPLAY_ITEMS_SETTING:
            return 0;
        default:
            return recorded;
        }
    case 0x31:
        if (setting == 0x230) return 0;
        if (setting != 0x1ca) return recorded;
        if (ui->alternate_style == 0) return 0x764u;
        return ui->alternate_style == 8 ? 0xde0u : recorded;
    case PLAYBACK_EVENT:
        return setting == 0x30a || setting == 0x325 || setting == 0x328 || setting == 0x32c ?
            0u : recorded;
    case 0x38:
        return setting == 0x4f ? 0u : recorded;
    case SETUP_EVENT:
        return setting == 9 || setting == 0x4f || setting == 0xbc ? 0u : recorded;
    case 0x5a:
        return setting == 0xd || setting == 0x1cd ? 0u : recorded;
    case SCREEN_SETUP_EVENT:
        if (setting == DISPLAY_ITEMS_SETTING) return 0;
        if (setting != 0x34) return recorded;
        if (!ui_setting_get_current_profile_value_forward(0x34, 0)) return 0x27u;
        speed = ui_setting_get_current_profile_value_forward(0x36, 0);
        /* The captions of speeds 0 to 9 count down from 0x32. */
        return speed >= 0 && speed <= 9 ? 0x32u - (unsigned int)speed : 0x28u;
    case 0xba:
        return setting == 0x125 ? 0u : recorded;
    case 0x7a:
        return setting == 0x18 ? 0u : recorded;
    case 0x60:
        return setting == 0xc0 ? 0u : recorded;
    case 0x2d:
    case 0x2e:
        return setting - 0x19bu < 2u ? 0u : recorded;
    case 0x3e:
    case 0x3f:
    case 0x5d:
        return 0;
    default:
        return recorded;
    }
}

unsigned int x70_menu_row_value_resource(const struct x70_menu_row *row, unsigned int key)
{
    if (!row || !row->node) return 0;
    if (row->flags & X70_MENU_ROW_LIVE_CAPTION) return caption_resource(row->node);
    return stock_caption(row, key, child_word(row->node, key, 0));
}

/* Stock popups list the row's own choice table: overlay_draw_choice_list
 * (0x019faaa4) reads each option's record word 1 (0x019fae7c) and skips
 * options whose availability is 3, as rows are. Type-5 tables are numeric
 * fields, never hidden; availability outside 0..3 does not hide. */
/* Which options of the last choice table read off stock's cursor are shown,
 * so a picker that reads its options every frame asks stock's availability
 * once per table instead of once per option and index. A table is read whole
 * on first use; its shown raw indices keep every query O(1). Valid while the
 * settings generation is unchanged and stock's cursor is elsewhere (when it
 * is here, the epoch branch reads stock's own status for every row). */
#define OPTION_CACHE_ROWS 128u
struct option_table {
    const struct x70_menu_node *node;
    unsigned int generation;
    unsigned int shown;                   /* shown entries */
    unsigned char state;                  /* 0 none, 1 ready, 2 too long */
    unsigned short shown_raw[OPTION_CACHE_ROWS];
};
/* Two tables: a picker and the page behind it are read in turn. */
static struct option_table option_tables[2];
static unsigned int option_table_next;

static int option_hidden(const struct x70_menu_node *node, unsigned int raw)
{
    if (node->value_4 == 5) return 0;
    return x70_menu_rows_body_status(node, raw, 0) == 3;
}

/* The table's shown raw indices, read once per node and settings generation.
 * Stock's availability is then asked once per table rather than once per
 * option and index, which is what a picker drawing its list each frame did.
 * Null for a type-5 numeric field, for a table stock's own cursor owns (its
 * status follows that cursor row by row without a generation), and for one
 * longer than the cache. */
/* The table already read for this node and settings generation: 1 with
 * *out set (null when it could not be cached), 0 when none was read. */
static int option_table_read(const struct x70_menu_node *node, unsigned int generation,
                             const struct option_table **out)
{
    unsigned int slot;
    for (slot = 0; slot < 2; ++slot)
        if (option_tables[slot].node == node &&
            option_tables[slot].generation == generation) {
            *out = option_tables[slot].state == 1 ? &option_tables[slot] : 0;
            return 1;
        }
    return 0;
}

static const struct option_table *option_table(const struct x70_menu_node *node)
{
    unsigned int generation, raw;
    struct option_table *table;
    const struct option_table *read;
    if (node->value_4 == 5 || x70_menu_rows_body_epoch(node)) return 0;
    generation = x70_settings_generation();
    if (option_table_read(node, generation, &read)) return read;
    table = &option_tables[option_table_next++ & 1u];
    table->node = node;
    table->generation = generation;
    table->shown = 0;
    table->state = 2;
    for (raw = 0; raw < OPTION_CACHE_ROWS; ++raw) {
        if (table_end(node, raw)) { table->state = 1; break; }
        if (!option_hidden(node, raw))
            table->shown_raw[table->shown++] = (unsigned short)raw;
    }
    if (table->state != 1) return 0;
    /* Stock's cursor or the settings may have moved while the table was read;
     * the rows then answer for that state, not this one. */
    if (x70_menu_rows_body_epoch(node) || x70_settings_generation() != generation) {
        table->state = 0;
        table->node = 0;
        return 0;
    }
    return table;
}

int x70_menu_node_option_shown(const struct x70_menu_node *node, unsigned int key)
{
    const struct option_table *table;
    unsigned int index, raw;
    if (!table_readable(node)) return -1;
    /* One key asks stock once, for that option: a row's current value need
     * not read the whole table. A table a picker already read answers. */
    if (node->value_4 != 5 && !x70_menu_rows_body_epoch(node) &&
        option_table_read(node, x70_settings_generation(), &table) && table) {
        for (index = 0; index < table->shown; ++index) {
            raw = table->shown_raw[index];
            if ((unsigned int)node->children_18[raw].key == key) return (int)raw;
        }
        return -1;
    }
    for (raw = 0; raw < TABLE_LIMIT && !table_end(node, raw); ++raw)
        if ((unsigned int)node->children_18[raw].key == key)
            return option_hidden(node, raw) ? -1 : (int)raw;
    return -1;
}

unsigned int x70_menu_node_option_count(const struct x70_menu_node *node)
{
    const struct option_table *table;
    unsigned int raw, count = 0;
    if (!table_readable(node)) return 0;
    if ((table = option_table(node))) return table->shown;
    for (raw = 0; raw < TABLE_LIMIT && !table_end(node, raw); ++raw)
        if (!option_hidden(node, raw)) ++count;
    return count;
}

unsigned int x70_menu_node_option_key(const struct x70_menu_node *node, unsigned int index)
{
    const struct option_table *table;
    unsigned int raw;
    if (!table_readable(node)) return ACTION_VALUE_NONE;
    if ((table = option_table(node)))
        return index < table->shown ?
            (unsigned int)node->children_18[table->shown_raw[index]].key :
            ACTION_VALUE_NONE;
    for (raw = 0; raw < TABLE_LIMIT && !table_end(node, raw); ++raw)
        if (!option_hidden(node, raw) && !index--)
            return (unsigned int)node->children_18[raw].key;
    return ACTION_VALUE_NONE;
}

static unsigned int append(char *out, unsigned int capacity, unsigned int used,
                           const char *text)
{
    unsigned int length = 0;
    if (!text) return used;
    while (text[length] && used + length + 1 < capacity) ++length;
    while (length && ((unsigned char)text[length] & 0xc0u) == 0x80u) --length;
    memcpy(out + used, text, length);
    out[used + length] = 0;
    return used + length;
}

static int plain_event(int event)
{
    return event == 1 || event == 0x82 || event == 0x85 || event == 0x8b || event == 0x9a;
}

/* overlay_draw_selection_value (0x01a0d920) replaces DIGITAL TELE-CONV.'s
 * record captions by focal length for the lens in use. */
static unsigned int option_replacement(const struct x70_menu_node *node, unsigned int key)
{
    int group, raw;
    unsigned int recorded;
    if (!plain_event(node->index_0) || node->id_8 != 0x14 || !ov48_ui.value) return 0;
    /* A mod that stands for the setting writes its own text resource where
     * stock's table holds the compact caption (stock_caption reads the same
     * word for the row). */
    raw = x70_menu_node_option_shown(node, key);
    if (raw >= 0) {
        recorded = (unsigned int)(node->records_1c[raw].word[1] ?
            node->records_1c[raw].word[1] : node->records_1c[raw].word[0]);
        if (x70_text_id((x70_resource_id)recorded)) return recorded;
    }
    group = ov48_ui.value->descriptor_group;
    return x70_teleconverter_caption(key, group == 1);
}

/* The second column overlay_draw_selection_value draws after the record
 * caption: MOVIE MODE's frame rate (0x01a0e358 table) and SELECT CUSTOM
 * SETTING's film simulation for each custom slot. */
static unsigned int option_detail(const struct x70_menu_node *node, unsigned int key)
{
    unsigned int film;
    if (node->index_0 == 0x1e && node->id_8 == 0x185) {
        if (key <= 9u) return 0x752u + key;
        if (key == 0xeu) return 0x75du;
        if (key == 0xfu) return 0x75eu;
        if (key == 0xbu || key == 0x13u || key == 0x15u) return 0xde0u;
        return 0;
    }
    if (plain_event(node->index_0) && (node->id_8 == 0x26 || node->id_8 == 0x27) &&
        key <= 6u) {
        film = uicom_map_setting_code(0x27, key, 0, 1);
        film = ui_profile_setting_read_forward(0x19a, 0, 0, film);
        film = uicom_map_setting_code(0x19a, film, 1, 0);
        return (unsigned int)ui_menu_read_child_record_word(0x29, 0x19a, (int)film, 1);
    }
    return 0;
}

void x70_menu_node_option_caption(const struct x70_menu_node *node, unsigned int key,
                                  int omit_icon, char *out, unsigned int capacity)
{
    int raw;
    const struct x70_menu_record *record;
    unsigned int resource, detail, used;

    if (!out || !capacity) return;
    out[0] = 0;
    raw = x70_menu_node_option_shown(node, key);
    if (raw < 0) return;
    record = &node->records_1c[raw];
    resource = option_replacement(node, key);
    if (!resource)
        resource = (unsigned int)(record->word[1] ? record->word[1] : record->word[0]);
    if (!resource || (resource & 0xffff0000u) == 0xff000000u) return;
    /* Focal draws the option artwork in its own icon column. Keep the text
     * resource's words, but omit its leading glyph so the icon appears once. */
    used = append(out, capacity, 0, x70_action_resource_caption(resource, omit_icon));
    detail = option_detail(node, key);
    if (!detail || (detail & 0xffff0000u) == 0xff000000u) return;
    if (used) used = append(out, capacity, used, "  ");
    (void)append(out, capacity, used, x70_action_resource_caption(detail, 0));
}

unsigned int x70_menu_node_option_artwork(const struct x70_menu_node *node, unsigned int key)
{
    int raw = x70_menu_node_option_shown(node, key);
    const struct x70_menu_record *record;
    if (raw < 0) return 0;
    record = &node->records_1c[raw];
    return x70_action_resource_artwork((unsigned int)(
        record->word[1] ? record->word[1] : record->word[0]));
}

/* Tab rails. SET-UP has five shooting tabs and three of its own; the
 * shooting menu five of its own (two in a mode with fewer pages) and three
 * SET-UP tabs; in playback, SET-UP and PLAYMENU three each. Tabs of the
 * other root preview its rows. */

static unsigned int root_title(const struct x70_menu_node *root, unsigned int *vector)
{
    *vector = 0;
    if (root->index_0 == SETUP_EVENT) {
        *vector = SETUP_TITLE_VECTOR;
        return SETUP_TITLE;
    }
    if (root->index_0 == SHOOTING_EVENT) return SHOOTING_TITLE;
    if (root->index_0 == PLAYBACK_EVENT) return PLAYBACK_TITLE;
    return 0;
}

static unsigned int tab_count(const struct x70_menu_node *root, unsigned int pages)
{
    if (root->index_0 == PLAYBACK_EVENT ||
        (root->index_0 == SETUP_EVENT && playback_context()))
        return PLAYBACK_TAB_COUNT;
    if (root->index_0 == SETUP_EVENT) return SETUP_TAB_COUNT;
    if (root->index_0 == SHOOTING_EVENT)
        return (g_00c9aafc && g_00c9aafc->value_0 == 0x2c ? 2u : 5u) + SECONDARY_TAB_COUNT;
    return pages;
}

static unsigned int page_count(unsigned int rows, unsigned int page_size)
{
    return page_size ? (rows + page_size - 1u) / page_size : 0u;
}

static unsigned char page_value(unsigned int value)
{
    return (unsigned char)(value > 255u ? 255u : value);
}

/* Pages of a root as its own tabs number them. */
static unsigned int section_pages(const struct x70_menu_node *root)
{
    int rows = x70_menu_node_row_count(root);
    unsigned int pages, tabs;
    if (!root || root->value_c <= 0 || rows <= 0) return 1;
    pages = page_count((unsigned int)rows, (unsigned int)root->value_c);
    if (root->index_0 == SETUP_EVENT && pages > SECONDARY_TAB_COUNT)
        pages = SECONDARY_TAB_COUNT;
    else if (root->index_0 == SHOOTING_EVENT) {
        tabs = tab_count(root, pages);
        if (pages > tabs - SECONDARY_TAB_COUNT) pages = tabs - SECONDARY_TAB_COUNT;
    }
    return pages ? pages : 1u;
}

static void tab_show(struct x70_menu_tab *tab, const struct x70_menu_node *root)
{
    tab->root = root;
    tab->title = root_title(root, &tab->title_vector);
}

static void tab_rows(struct x70_menu_tab *tab, unsigned int first, unsigned int rows,
                     unsigned int page_size)
{
    tab->first_row = (unsigned short)first;
    tab->row_count = (unsigned short)(rows - first > page_size ? page_size : rows - first);
}

static void playback_tabs(const struct x70_menu_node *root, struct x70_menu_tab *tabs,
                          unsigned int rows, unsigned int page_size, unsigned int group)
{
    const struct ov48u_tree_icon_record *playback = ov48u_tree_secondary_icons + group * 3;
    const struct x70_menu_node *other = root->index_0 == SETUP_EVENT ?
        PLAYBACK_ROOT : &ui_setup_menu_node;
    unsigned int pages = page_count(rows, page_size), own = root->index_0 == SETUP_EVENT ? 3u : 0u;
    unsigned int foreign = own ? 0u : 3u, i;

    for (i = 0; i < 3u; ++i) {
        struct x70_menu_tab *mine = &tabs[own + i], *theirs = &tabs[foreign + i];
        tabs[i].tab_vector = playback[i].normal;
        tabs[3u + i].tab_vector = ov48u_tree_footer_icon_rows[group][i][1];
        mine->section_page = page_value(i < pages ? i : pages - 1u);
        mine->section_pages = page_value(pages);
        if (i * page_size < rows) tab_rows(mine, i * page_size, rows, page_size);
        tab_show(theirs, other);
        if (foreign + i < 3u) theirs->badge_color = PLAYBACK_BADGE;
        if (own + i < 3u) mine->badge_color = PLAYBACK_BADGE;
    }
}

static void root_tabs(const struct x70_menu_node *root, struct x70_menu_tab *tabs,
                      unsigned int count, unsigned int rows, unsigned int page_size)
{
    unsigned int group = ov48u_palette_selection.kind == 0 ? 1u :
        ov48u_palette_selection.kind == 2 ? 2u : 0u;
    const struct ov48u_tree_icon_record *primary = ov48u_tree_primary_icons + group * 5;
    unsigned int pages = page_count(rows, page_size), selected = ov48u_tree_items.page;
    unsigned int i, offset = 0, mapped = pages, primary_count, other_pages;

    for (i = 0; i < count; ++i) {
        tabs[i] = (struct x70_menu_tab){.section_pages = page_value(pages ? pages : 1u)};
        tab_show(&tabs[i], root);
    }
    if (count == PLAYBACK_TAB_COUNT) {
        playback_tabs(root, tabs, rows, page_size, group);
        return;
    }
    if (root->index_0 != SETUP_EVENT && root->index_0 != SHOOTING_EVENT) {
        for (i = 0; i < pages && i < count; ++i) {
            tab_rows(&tabs[i], i * page_size, rows, page_size);
            tabs[i].section_page = page_value(i);
            tabs[i].section_pages = page_value(pages);
        }
        return;
    }
    primary_count = count - SECONDARY_TAB_COUNT;
    if (root->index_0 == SETUP_EVENT) {
        for (i = 0; i < 5u && i < count; ++i) tabs[i].tab_vector = primary[i].normal;
        for (i = 0; i < SECONDARY_TAB_COUNT && 5u + i < count; ++i)
            tabs[5u + i].tab_vector = ov48u_tree_footer_icon_rows[group][i][i == selected ? 0 : 1];
        offset = 5u;
        if (mapped > SECONDARY_TAB_COUNT) mapped = SECONDARY_TAB_COUNT;
    } else {
        for (i = 0; i < primary_count; ++i)
            tabs[i].tab_vector = selected == i ? primary[i].selected : primary[i].normal;
        for (i = 0; i < SECONDARY_TAB_COUNT; ++i)
            tabs[primary_count + i].tab_vector = ov48u_tree_footer_icon_rows[group][i][1];
        if (mapped > primary_count) mapped = primary_count;
    }
    for (i = 0; i < mapped; ++i) {
        tab_rows(&tabs[offset + i], i * page_size, rows, page_size);
        if (root->index_0 == SHOOTING_EVENT && i + 1u == mapped)
            tabs[offset + i].row_count = (unsigned short)(rows - i * page_size);
        tabs[offset + i].section_page = page_value(i);
        tabs[offset + i].section_pages = page_value(mapped);
    }
    if (root->index_0 == SHOOTING_EVENT) {
        other_pages = section_pages(&ui_setup_menu_node);
        for (i = 0; i < SECONDARY_TAB_COUNT; ++i) {
            struct x70_menu_tab *tab = &tabs[primary_count + i];
            tab_show(tab, &ui_setup_menu_node);
            tab->section_page = page_value(i < other_pages ? i : other_pages - 1u);
            tab->section_pages = page_value(other_pages);
        }
    } else {
        for (i = 0; i < SECONDARY_TAB_COUNT && offset + i < count; ++i) {
            tabs[offset + i].section_page = page_value(i < mapped ? i : mapped - 1u);
            tabs[offset + i].section_pages = page_value(mapped);
        }
        other_pages = section_pages(&ui_shooting_menu_node);
        tab_show(&tabs[0], &ui_shooting_menu_node);
        tabs[0].section_page = 0;
        tabs[0].section_pages = page_value(other_pages);
    }
}

/* The other root's rows fill its tabs, page by page. */
static void foreign_tabs(const struct x70_menu_node *root, const struct x70_menu_node *preview,
                         struct x70_menu_tab *tabs, unsigned int count, unsigned int rows)
{
    unsigned int page_size = (unsigned int)preview->value_c;
    unsigned int first = root->index_0 != SETUP_EVENT ? count - SECONDARY_TAB_COUNT : 0u;
    unsigned int limit = root->index_0 != SETUP_EVENT ? count : count - SECONDARY_TAB_COUNT;
    unsigned int pages = section_pages(preview), i;

    for (i = 0; first + i < limit && i * page_size < rows; ++i) {
        struct x70_menu_tab *tab = &tabs[first + i];
        tab_rows(tab, i * page_size, rows, page_size);
        if (preview->index_0 == SHOOTING_EVENT && first + i + 1u == limit)
            tab->row_count = (unsigned short)(rows - i * page_size);
        tab_show(tab, preview);
        tab->foreign = 1;
        tab->section_page = page_value(i);
        tab->section_pages = page_value(pages);
    }
}

int x70_menu_root_tabs(const struct x70_menu_node *root, struct x70_menu_tab *tabs,
                       unsigned int capacity)
{
    const struct x70_menu_node *preview;
    int rows = x70_menu_node_row_count(root), preview_rows = 0;
    unsigned int page_size, pages, count;

    if (!tabs || !table_readable(root) || root->index_0 < 0 || root->value_c <= 0 ||
        rows <= 0)
        return -1;
    page_size = (unsigned int)root->value_c;
    pages = page_count((unsigned int)rows, page_size);
    count = tab_count(root, pages);
    if (!count || count > capacity) return -1;
    if ((root->index_0 == SETUP_EVENT && pages > SECONDARY_TAB_COUNT) ||
        (root->index_0 == PLAYBACK_EVENT && pages > count - SECONDARY_TAB_COUNT))
        return -1;
    preview = root->index_0 == SHOOTING_EVENT || root->index_0 == PLAYBACK_EVENT ?
        &ui_setup_menu_node : root->index_0 == SETUP_EVENT ?
        (playback_context() ? PLAYBACK_ROOT : &ui_shooting_menu_node) : 0;
    if (preview) {
        preview_rows = x70_menu_node_row_count(preview);
        if (preview->value_c <= 0 || !table_readable(preview) || preview_rows < 0)
            return -1;
    }
    root_tabs(root, tabs, count, (unsigned int)rows, page_size);
    if (preview_rows) foreign_tabs(root, preview, tabs, count, (unsigned int)preview_rows);
    return (int)count;
}
