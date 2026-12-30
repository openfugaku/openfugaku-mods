#include "x70_menu.h"
#include "x70_menu_rows.h"
#include <stdint.h>

#define ROW_TABLE_LIMIT 1000u

/* Only table bounds are retained. Stock tables are immutable after binding;
 * declared pages can replace their rows at a presentation or setting change.
 * Availability and row contents are still read on every request. */
#define RAW_TABLES 4
static struct {
    const struct x70_menu_node *node;
    const struct x70_menu_child *children;
    const struct x70_menu_record *records;
    unsigned int count, generation, presentation;
} raw_tables[RAW_TABLES];
static unsigned int raw_table_next;

unsigned int x70_menu_node_raw_count(const struct x70_menu_node *node)
{
    unsigned int generation, presentation, slot, count = 0;
    if (!node || !node->children_18 || !node->records_1c ||
        ((uintptr_t)node->children_18 & 3u) || ((uintptr_t)node->records_1c & 3u)) return 0;
    generation = x70_settings_generation();
    presentation = x70_menu_page_presentation_generation();
    for (slot = 0; slot < RAW_TABLES; ++slot)
        if (raw_tables[slot].node == node && raw_tables[slot].children == node->children_18 &&
            raw_tables[slot].records == node->records_1c &&
            raw_tables[slot].generation == generation &&
            raw_tables[slot].presentation == presentation)
            return raw_tables[slot].count;
    while (count < ROW_TABLE_LIMIT && !(node->children_18[count].key == (int)X70_MENU_CHILD_END_KEY &&
           !node->children_18[count].node)) ++count;
    slot = raw_table_next++ % RAW_TABLES;
    raw_tables[slot].node = node;
    raw_tables[slot].children = node->children_18;
    raw_tables[slot].records = node->records_1c;
    raw_tables[slot].count = count;
    raw_tables[slot].generation = generation;
    raw_tables[slot].presentation = presentation;
    return count;
}

