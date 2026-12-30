/* Menu rows read on demand: visible-row iteration over a node's child table,
 * with the mod rows lib/menu's bindings merged into it. */
#include "x70_menu.h"
#include <stdint.h>
#include "fujimod_actions.h"
#include "rows_body.h"

#define ROW_TABLE_LIMIT 1000u

/* The last node read: its visible row count and the last row found, so a
 * list reading rows in order scans the table once. Valid while the settings
 * and page-presentation generations and the body's epoch are unchanged. */
static struct {
    const struct x70_menu_node *node;
    unsigned int generation, presentation, epoch;
    int count;                  /* -1 until known */
    unsigned int index, raw;    /* last visible row found and its raw index */
    unsigned char positioned;
} row_cache;

/* A table that can be walked: both its arrays address words. A node whose
 * table was never written holds whatever its slot held, and scanning that
 * runs to ROW_TABLE_LIMIT at every read. */
static int row_table_readable(const struct x70_menu_node *node)
{
    return node && node->children_18 && node->records_1c &&
        !((uintptr_t)node->children_18 & 3u) && !((uintptr_t)node->records_1c & 3u);
}

static int row_table_end(const struct x70_menu_node *node, unsigned int raw)
{
    return node->children_18[raw].key == (int)X70_MENU_CHILD_END_KEY &&
        !node->children_18[raw].node;
}

/* 1 with *status for a shown row, 0 for a hidden one, -1 when unreadable. */
static int row_status(const struct x70_menu_node *node, unsigned int raw,
                      const struct x70_menu_item *item, int *status)
{
    int value;
    if (item && !x70_menu_item_shown(item)) return 0;
    value = x70_menu_rows_body_status(node, raw, item);
    if (value < 0 || value > 3) return -1;
    if (item && item->heading) value = 2;
    *status = value;
    return value != 3;
}

static void row_cache_refresh(const struct x70_menu_node *node)
{
    unsigned int generation = x70_settings_generation();
    unsigned int presentation = x70_menu_page_presentation_generation();
    unsigned int epoch = x70_menu_rows_body_epoch(node);
    if (row_cache.node == node && row_cache.generation == generation &&
        row_cache.presentation == presentation && row_cache.epoch == epoch)
        return;
    row_cache.node = node;
    row_cache.generation = generation;
    row_cache.presentation = presentation;
    row_cache.epoch = epoch;
    row_cache.count = -1;
    row_cache.positioned = 0;
}

/* Find visible row `index`: 1 with its raw index and status, 0 past the end
 * (recording the count), -1 when unreadable. */
static int row_find(const struct x70_menu_node *node, unsigned int index,
                    unsigned int *raw_out, int *status_out)
{
    unsigned int raw = 0, visible = 0;
    int status = 0, shown;

    if (!row_table_readable(node)) return -1;
    row_cache_refresh(node);
    if (row_cache.count >= 0 && index >= (unsigned int)row_cache.count) return 0;
    if (row_cache.positioned && row_cache.index <= index) {
        raw = row_cache.raw;
        visible = row_cache.index;
    }
    for (; raw < ROW_TABLE_LIMIT; ++raw) {
        if (row_table_end(node, raw)) {
            row_cache.count = (int)visible;
            return 0;
        }
        shown = row_status(node, raw, x70_menu_row_item(node, raw), &status);
        if (shown < 0) return -1;
        if (!shown) continue;
        if (visible == index) {
            row_cache.index = visible;
            row_cache.raw = raw;
            row_cache.positioned = 1;
            *raw_out = raw;
            *status_out = status;
            return 1;
        }
        ++visible;
    }
    return -1;
}

int x70_menu_node_row_count(const struct x70_menu_node *node)
{
    unsigned int raw;
    int status;
    if (row_find(node, ~0u, &raw, &status) < 0) return -1;
    return row_cache.count;
}

int x70_menu_node_key_status(const struct x70_menu_node *node, unsigned int key)
{
    unsigned int raw;
    int status, shown;
    if (!row_table_readable(node)) return -1;
    for (raw = 0; raw < ROW_TABLE_LIMIT && !row_table_end(node, raw); ++raw) {
        if ((unsigned int)node->children_18[raw].key != key) continue;
        shown = row_status(node, raw, x70_menu_row_item(node, raw), &status);
        if (shown < 0) return -1;
        return shown ? status : 3;
    }
    return -1;
}

static int item_has_choices(const struct x70_menu_item *item)
{
    return item && x70_menu_item_setting(item) >= X70_MOD_SETTING_FIRST &&
        (item->dynamic_choices ? item->dynamic_choices->apply != 0 :
         item->choices && item->value);
}

static void row_fill(const struct x70_menu_node *node, unsigned int raw, int status,
                     unsigned int index, struct x70_menu_row *row)
{
    const struct x70_menu_item *item = x70_menu_row_item(node, raw);
    *row = (struct x70_menu_row){
        .parent = node, .child = node->children_18[raw].node,
        .node = node->children_18[raw].node, .item = item,
        .key = (unsigned int)node->children_18[raw].key,
        .raw = (unsigned short)raw, .index = (unsigned short)index,
        .status = (unsigned char)status,
        .flags = item_has_choices(item) ? X70_MENU_ROW_ITEM_CHOICES : 0u};
    x70_menu_rows_body_describe(row);
    if (item) {
        const char *text = item->label_text ? item->label_text(item) : item->label;
        if (item->heading) row->kind = X70_MENU_ROW_HEADING;
        row->icon = x70_menu_item_bitmap(item);
        if (text) {
            row->label = 0;
            row->label_text = text;
        }
    }
}

int x70_menu_node_row(const struct x70_menu_node *node, unsigned int index,
                      struct x70_menu_row *row)
{
    unsigned int raw;
    int status;

    if (!row || row_find(node, index, &raw, &status) <= 0) return -1;
    row_fill(node, raw, status, index, row);
    return 0;
}

int x70_menu_node_raw_row(const struct x70_menu_node *node, unsigned int raw,
                          struct x70_menu_row *row)
{
    int status = 3, shown;

    if (!row || raw >= x70_menu_node_raw_count(node)) return -1;
    shown = row_status(node, raw, x70_menu_row_item(node, raw), &status);
    if (shown < 0) return -1;
    if (shown) {
        row_fill(node, raw, status, 0, row);
    } else {
        /* A hidden row says what kind of row it is, so its identity does
         * not change when it is shown. Its declaration is not asked for a
         * label. */
        *row = (struct x70_menu_row){.parent = node, .child = node->children_18[raw].node,
            .node = node->children_18[raw].node, .item = x70_menu_row_item(node, raw),
            .key = (unsigned int)node->children_18[raw].key, .raw = (unsigned short)raw,
            .status = 3};
        x70_menu_rows_body_describe(row);
        if (row->item && row->item->heading) row->kind = X70_MENU_ROW_HEADING;
    }
    return shown;
}

unsigned int x70_menu_item_choice_count(const struct x70_menu_item *item)
{
    unsigned int index, capacity;
    if (!item) return 0;
    if (item->dynamic_choices)
        return item->dynamic_choices->count ? item->dynamic_choices->count(item) : 0;
    capacity = x70_menu_choice_capacity(item);
    for (index = 0; item->choices && index < capacity && item->choices[index].name;
         ++index) {}
    return index;
}

unsigned int x70_menu_item_choice_current(const struct x70_menu_item *item)
{
    unsigned int index, count;
    int current;

    if (!item) return ACTION_VALUE_NONE;
    count = x70_menu_item_choice_count(item);
    if (item->dynamic_choices) {
        current = item->dynamic_choices->current ?
            item->dynamic_choices->current(item) : -1;
        return current >= 0 && (unsigned int)current < count ?
            (unsigned int)current : ACTION_VALUE_NONE;
    }
    if (!item->value) return ACTION_VALUE_NONE;
    for (index = 0; index < count; ++index)
        if (READ(*item->value) == item->choices[index].value) return index;
    return ACTION_VALUE_NONE;
}

const char *x70_menu_item_choice_label(const struct x70_menu_item *item,
                                       unsigned int index)
{
    if (!item || index >= x70_menu_choice_capacity(item)) return 0;
    if (item->dynamic_choices)
        return item->dynamic_choices->label ?
            item->dynamic_choices->label(item, index) : 0;
    if (!item->choices || !item->choices[index].name) return 0;
    return item->choice_labels ? item->choice_labels[index] : item->choices[index].name;
}
