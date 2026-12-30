#include "xt1_option_node.h"
#include "x70_mod_settings.h"
#include "xt1_settings_rows.h"
#include "fm_memory_range.h"

#include <limits.h>

int xt1_option_node_build(const struct xt1_option_node *template_node,
    uint32_t setting_id, uint32_t parent_address,
    struct xt1_option_node *destination, struct xt1_option_child *children,
    unsigned int child_capacity, void *records, size_t record_bytes)
{
    struct xt1_option_node result;
    uintptr_t template_start, template_end;
    uintptr_t destination_start, destination_end;
    uintptr_t children_start, children_end;
    uintptr_t records_start, records_end;
    uintptr_t parent_start, parent_end;
    size_t child_bytes;
    unsigned int word;
    int count;

    if (!template_node || !destination || !children || !records ||
        !setting_id || !parent_address || (parent_address & 3u) ||
        ((uintptr_t)template_node & 3u) || ((uintptr_t)destination & 3u) ||
        ((uintptr_t)children & 3u) || ((uintptr_t)records & 3u) ||
        !child_capacity ||
        (size_t)child_capacity > (size_t)-1 / XT1_OPTION_CHILD_BYTES ||
        !record_bytes || !x70_mod_setting_is_registered(setting_id))
        return -1;

    child_bytes = (size_t)child_capacity * XT1_OPTION_CHILD_BYTES;
    if (!FM_memoryRange(template_node, XT1_OPTION_NODE_BYTES,
                       &template_start, &template_end) ||
        !FM_memoryRange(destination, XT1_OPTION_NODE_BYTES,
                       &destination_start, &destination_end) ||
        !FM_memoryRange(children, child_bytes, &children_start, &children_end) ||
        !FM_memoryRange(records, record_bytes, &records_start, &records_end) ||
        !FM_memoryRange((const void *)(uintptr_t)parent_address,
                       XT1_OPTION_NODE_BYTES, &parent_start, &parent_end))
        return -1;
    if ((uintptr_t)children > UINT32_MAX || (uintptr_t)records > UINT32_MAX)
        return -1;

    if (FM_memoryRangesOverlap(template_start, template_end, destination_start, destination_end) ||
        FM_memoryRangesOverlap(template_start, template_end, children_start, children_end) ||
        FM_memoryRangesOverlap(template_start, template_end, records_start, records_end) ||
        FM_memoryRangesOverlap(destination_start, destination_end, children_start, children_end) ||
        FM_memoryRangesOverlap(destination_start, destination_end, records_start, records_end) ||
        FM_memoryRangesOverlap(children_start, children_end, records_start, records_end) ||
        FM_memoryRangesOverlap(parent_start, parent_end, destination_start, destination_end) ||
        FM_memoryRangesOverlap(parent_start, parent_end, children_start, children_end) ||
        FM_memoryRangesOverlap(parent_start, parent_end, records_start, records_end))
        return -1;

    for (word = 0; word < 11; ++word)
        result.word[word] = template_node->word[word];
    result.word[2] = setting_id;
    result.word[7] = parent_address;

    count = xt1_setting_choice_rows(setting_id, (uint32_t *)children,
        child_capacity, records, record_bytes);
    if (count < 0) return -1;

    result.word[8] = (uint32_t)(uintptr_t)children;
    result.word[9] = (uint32_t)(uintptr_t)records;
    for (word = 0; word < 11; ++word)
        destination->word[word] = result.word[word];
    return count;
}
