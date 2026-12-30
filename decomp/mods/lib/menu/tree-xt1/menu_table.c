#include "xt1_menu_table.h"
#include "x70_mod_settings.h"
#include "fm_memory_range.h"

int xt1_menu_node_append_child(const struct xt1_option_node *template_node,
    unsigned int source_rows, uint32_t row_key,
    const struct xt1_option_node *option_node,
    const struct xt1_menu_record *option_record,
    struct xt1_option_node *destination_node,
    struct xt1_option_child *children, unsigned int child_capacity,
    struct xt1_menu_record *records, unsigned int record_capacity)
{
    struct xt1_option_node result;
    struct xt1_menu_record appended_record;
    const struct xt1_option_child *source_children;
    const struct xt1_menu_record *source_records;
    uintptr_t template_start, template_end, option_start, option_end;
    uintptr_t destination_start, destination_end;
    uintptr_t source_children_start, source_children_end;
    uintptr_t source_records_start, source_records_end;
    uintptr_t children_start, children_end, records_start, records_end;
    size_t source_child_bytes, source_record_bytes;
    size_t output_child_bytes, output_record_bytes;
    unsigned int index, previous;
    uint32_t option_id, destination_address;

    if (!template_node || !option_node || !option_record || !destination_node ||
        !children || !records || !source_rows ||
        source_rows > XT1_MENU_TABLE_MAX_ROWS || row_key == XT1_MENU_TABLE_END_KEY ||
        source_rows > (unsigned int)-1 - 2u ||
        child_capacity < source_rows + 2u ||
        record_capacity < source_rows + 1u ||
        (uintptr_t)template_node > UINT32_MAX ||
        (uintptr_t)option_node > UINT32_MAX ||
        (uintptr_t)destination_node > UINT32_MAX ||
        (uintptr_t)children > UINT32_MAX || (uintptr_t)records > UINT32_MAX ||
        (uintptr_t)option_record > UINT32_MAX ||
        ((uintptr_t)template_node & 3u) || ((uintptr_t)option_node & 3u) ||
        ((uintptr_t)destination_node & 3u) || ((uintptr_t)children & 3u) ||
        ((uintptr_t)records & 3u) || ((uintptr_t)option_record & 3u))
        return -1;

    option_id = option_node->word[2];
    destination_address = (uint32_t)(uintptr_t)destination_node;
    if (!x70_mod_setting_is_registered(option_id) ||
        option_node->word[7] != destination_address ||
        !template_node->word[8] || (template_node->word[8] & 3u) ||
        !template_node->word[9] || (template_node->word[9] & 3u) ||
        !option_node->word[8] || (option_node->word[8] & 3u) ||
        !option_node->word[9] || (option_node->word[9] & 3u))
        return -1;

    source_children = (const struct xt1_option_child *)(uintptr_t)template_node->word[8];
    source_records = (const struct xt1_menu_record *)(uintptr_t)template_node->word[9];
    source_child_bytes = ((size_t)source_rows + 1u) * sizeof(*source_children);
    source_record_bytes = (size_t)source_rows * sizeof(*source_records);
    output_child_bytes = ((size_t)source_rows + 2u) * sizeof(*children);
    output_record_bytes = ((size_t)source_rows + 1u) * sizeof(*records);

    if (!FM_memoryRange(template_node, XT1_OPTION_NODE_BYTES,
                       &template_start, &template_end) ||
        !FM_memoryRange(option_node, XT1_OPTION_NODE_BYTES,
                       &option_start, &option_end) ||
        !FM_memoryRange(destination_node, XT1_OPTION_NODE_BYTES,
                       &destination_start, &destination_end) ||
        !FM_memoryRange(source_children, source_child_bytes,
                       &source_children_start, &source_children_end) ||
        !FM_memoryRange(source_records, source_record_bytes,
                       &source_records_start, &source_records_end) ||
        !FM_memoryRange(children, output_child_bytes, &children_start, &children_end) ||
        !FM_memoryRange(records, output_record_bytes, &records_start, &records_end))
        return -1;

    if (FM_memoryRangesOverlap(template_start, template_end, option_start, option_end) ||
        FM_memoryRangesOverlap(template_start, template_end, destination_start, destination_end) ||
        FM_memoryRangesOverlap(template_start, template_end, children_start, children_end) ||
        FM_memoryRangesOverlap(template_start, template_end, records_start, records_end) ||
        FM_memoryRangesOverlap(option_start, option_end, destination_start, destination_end) ||
        FM_memoryRangesOverlap(option_start, option_end, children_start, children_end) ||
        FM_memoryRangesOverlap(option_start, option_end, records_start, records_end) ||
        FM_memoryRangesOverlap(destination_start, destination_end, children_start, children_end) ||
        FM_memoryRangesOverlap(destination_start, destination_end, records_start, records_end) ||
        FM_memoryRangesOverlap(children_start, children_end, records_start, records_end) ||
        FM_memoryRangesOverlap(source_children_start, source_children_end, destination_start, destination_end) ||
        FM_memoryRangesOverlap(source_children_start, source_children_end, children_start, children_end) ||
        FM_memoryRangesOverlap(source_children_start, source_children_end, records_start, records_end) ||
        FM_memoryRangesOverlap(source_records_start, source_records_end, destination_start, destination_end) ||
        FM_memoryRangesOverlap(source_records_start, source_records_end, children_start, children_end) ||
        FM_memoryRangesOverlap(source_records_start, source_records_end, records_start, records_end))
        return -1;

    for (index = 0; index < source_rows; ++index) {
        uint32_t key = source_children[index].key;
        if (key == XT1_MENU_TABLE_END_KEY || key == row_key) return -1;
        for (previous = 0; previous < index; ++previous)
            if (source_children[previous].key == key) return -1;
    }
    if (source_children[source_rows].key != XT1_MENU_TABLE_END_KEY ||
        source_children[source_rows].child_pointer != 0)
        return -1;

    /* Everything that can reject the request is checked before any output is
     * touched. The final descriptor copy publishes only completed tables. */
    for (index = 0; index < 11; ++index)
        result.word[index] = template_node->word[index];
    appended_record = *option_record;
    for (index = 0; index < source_rows; ++index) {
        children[index] = source_children[index];
        records[index] = source_records[index];
    }
    children[source_rows].key = row_key;
    children[source_rows].child_pointer = (uint32_t)(uintptr_t)option_node;
    records[source_rows] = appended_record;
    children[source_rows + 1u].key = XT1_MENU_TABLE_END_KEY;
    children[source_rows + 1u].child_pointer = 0;
    result.word[8] = (uint32_t)(uintptr_t)children;
    result.word[9] = (uint32_t)(uintptr_t)records;
    for (index = 0; index < 11; ++index)
        destination_node->word[index] = result.word[index];
    return (int)(source_rows + 1u);
}
